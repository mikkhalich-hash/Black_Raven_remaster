// core/sim_move — движение, маршруты и оглядывание: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/path.h.
#include "core/sim_internal.h"

#include <cstdlib>
#include <utility>
#include <vector>

namespace br {

namespace {

// Приближает значение к цели на шаг, не перескакивая её.
//
// Вход: value — текущее; target — цель; step — шаг (больше нуля).
// Выход: новое значение, не дальше цели.
int approach(int value, int target, int step) {
    if (value < target) return (target - value <= step) ? target : value + step;
    if (value > target) return (value - target <= step) ? target : value - step;
    return value;
}

// Двигает юнита к центру клетки (nx, ny).
//
// Логика: оси двигаются раздельно. Сначала пробуем шаг по X, потом по Y,
// и каждый проверяем по сетке. Так юнит не застревает на диагональном
// углу: если по диагонали мешает стена, он проскользит вдоль неё.
//
// Вход: u — юнит (меняется); nx, ny — клетка, к центру которой идём;
//       speedPixels — сколько пикселей за тик; grid — проходимость.
bool enemyInCell(const SimState& state, int x, int y, int owner, int ignoreId) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == ignoreId) continue;
        if (other.owner != owner &&
            other.x / kCellUnits == x && other.y / kCellUnits == y)
            return true;
    }
    return false;
}

void moveToward(UnitState& u, int nx, int ny, int orthoSpeed,
                int diagSpeed, const SimState& state) {
    const PathGrid& grid = state.grid;
    const int tx = cellCenter(nx);
    const int ty = cellCenter(ny);
    const int speedPixels =
        (u.x != tx && u.y != ty) ? diagSpeed : orthoSpeed;
    const int step = speedPixels * kSubPixel;

    // Направление поставим после шага — по фактическому смещению.
    // Раньше оно считалось от центра целевой клетки, и после прохода
    // центра спрайт разворачивался назад: юнит «шёл спиной».
    const int oldX = u.x;
    const int oldY = u.y;
    const int oldCx = cellOf(oldX);
    const int oldCy = cellOf(oldY);

    if (u.x != tx) {
        const int nxp = approach(u.x, tx, step);
        const int gx = cellOf(nxp), gy = cellOf(u.y);
        if (grid.free(gx, gy) && !enemyInCell(state, gx, gy, u.owner, u.id))
            u.x = nxp;
    }
    if (u.y != ty) {
        const int nyp = approach(u.y, ty, step);
        const int gx = cellOf(u.x), gy = cellOf(nyp);
        const bool diagCornerFree =
            (gx == oldCx || gy == oldCy) ||
            (grid.free(gx, oldCy) && grid.free(oldCx, gy));
        if (diagCornerFree && grid.free(gx, gy) &&
            !enemyInCell(state, gx, gy, u.owner, u.id)) {
            u.y = nyp;
        }
    }

    // Направление — по реальному смещению за тик. Если юнит не сдвинулся,
    // смотрим туда же, куда и раньше.
    if (u.x != oldX || u.y != oldY) {
        u.direction = dirBetween(u.x - oldX, u.y - oldY);
    } else {
        ++u.stuckTicks;
    }
}

// Занята ли клетка юнитом, через которого нельзя пройти.
//
// Идущие союзники друг друга пропускают; стоящие/работающие союзники и любые
// враги блокируют клетку. Спрятанные в шахте рабочие не занимают карту.
bool blockingUnitAt(const SimState& state, int x, int y, int owner,
                    int ignoreId) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.inside || u.id == ignoreId) continue;
        if (u.owner == owner && u.action == UnitAction::Move) continue;
        // Настройка «пропускать ожидающих»: союзник, который стоит в
        // ожидании доступа с активным приказом добычи/доставки, не
        // считается стеной. Иначе очередь из ожидающих запирает проход.
        if (u.owner == owner && state.peasantPassWaiting &&
            owner == state.playerSide && u.action == UnitAction::Idle &&
            u.timer > 0 &&
            (u.harvestX >= 0 || u.harvestPhase == 2))
            continue;
        if (u.x / kCellUnits == x && u.y / kCellUnits == y) return true;
    }
    return false;
}

// Занята ли клетка любым живым юнитом (для проверки остановки).
bool unitAtCell(const SimState& state, int x, int y, int ignoreId) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.id == ignoreId) continue;
        if (u.x / kCellUnits == x && u.y / kCellUnits == y) return true;
    }
    return false;
}

// Оглядывание стоящего юнита: шаг поворота и паузы (тиков при 50 Гц).
// Медленно и с разбросом: шаг 40..70 тиков (0,8..1,4 с), пауза между
// поворотами 150..450 тиков (3..9 с). Юнит выглядит осматривающимся,
// а не дёргающимся.
constexpr int kIdleStepMin = 40;     // минимум тиков на шаг поворота
constexpr int kIdleStepMax = 70;     // максимум тиков на шаг
constexpr int kIdlePauseMin = 150;   // ~3 с
constexpr int kIdlePauseMax = 450;   // ~9 с

}  // namespace

// Приказ движения. keepHarvest=true используют добыча и охрана: шаг к
// источнику или складу не должен отменять сам приказ добычи.
bool moveOrderInternal(SimState& state, int unitId, int x, int y,
                       bool keepHarvest, bool clearWaypoints) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;
    // Новый приказ движения отменяет добычу: иначе рабочий дойдёт до
    // указанной клетки и сам вернётся к лесу или к шахте.
    if (!keepHarvest) {
        if (u->harvestX >= 0 || u->harvestPhase != 0)
            stopHarvestLoop(state, unitId);
        if (u->buildType >= 0)
            handoffPrimaryBuilder(
                state, u->id, u->buildId,
                (u->buildSiteX >= 0) ? u->buildSiteX : u->targetX,
                (u->buildSiteY >= 0) ? u->buildSiteY : u->targetY);
        // Ручной приказ движения/атаки снимает ремонт, стройку и
        // приказ по зданию, иначе updateRepair снова «приклеит» юнита.
        u->repairBuildingId = -1;
        u->buildType = -1;
        u->buildId = -1;
        u->buildSiteX = -1;
        u->buildSiteY = -1;
        u->buildTicksLeft = 0;
        u->targetBuildingId = -1;
        u->attackPhase = 0;
        u->attackTicksLeft = 0;
    }

    const int sx = cellOf(u->x);
    const int sy = cellOf(u->y);

    // Приказ в собственную клетку: считаем его выполненным сразу.
    // Иначе findPath(start==goal) пуст, а keepHarvest-проверка ниже
    // ошибочно возвращала false на свободной клетке входа.
    if (sx == x && sy == y) {
        u->targetX = x;
        u->targetY = y;
        u->path.clear();
        u->pathIndex = 0;
        u->stuckTicks = 0;
        snapToCellCenter(*u);
        u->action = UnitAction::Idle;
        u->accessRetry = 0;
        return true;
    }

    // Маршрут считается по сетке, где клетки врагов закрыты. Свои
    // клетки не закрываем: сквозь своих проходить разрешено.
    // Копируем базовую сетку в переиспользуемый буфер без новой
    // аллокации вектора на каждый приказ движения.
    PathGrid& grid = state.moveScratchGrid_;
    grid.width = state.grid.width;
    grid.height = state.grid.height;
    grid.blocked = state.grid.blocked;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == u->id) continue;
        // Своих пропускаем только на ходу: стоящий/работающий занимает
        // клетку и должен обходиться.
        if (other.owner == u->owner && other.action == UnitAction::Move)
            continue;
        const int ox = cellOf(other.x);
        const int oy = cellOf(other.y);
        if (ox < 0 || oy < 0 || ox >= grid.width || oy >= grid.height) continue;
        grid.blocked[std::size_t(oy) * std::size_t(grid.width) +
                     std::size_t(ox)] = 1;
    }

    // Своя клетка всегда свободна для выхода: юнит должен покинуть её,
    // даже если там же стоит другой юнит той же стороны. Иначе двое,
    // вставшие на одну клетку (например, у одного дерева), блокируют
    // друг другу точку отправления, и findPath сразу возвращает пустой
    // маршрут — отряд «замирает» на месте.
    grid.blocked[std::size_t(sy) * std::size_t(grid.width) +
                 std::size_t(sx)] = 0;

    std::vector<int> path = findPath(grid, sx, sy, x, y);

    // Пути нет: как в оригинале, идём к ближайшей доступной клетке
    // вокруг цели. Для доставки ресурсов (keepHarvest) не подменяем цель
    // на дальнюю клетку в 2..6 тайлах от склада — сразу возвращаем false.
    if (path.empty()) {
        // Для доставки ресурсов цель — свободная клетка периметра склада;
        // подменять её дальней клеткой нельзя. Для дерева/шахты цель —
        // непроходимый тайл, и запасной перебор вокруг него нужен: внутри
        // findPath ищет только соседей r=1, а у 3×3-рудника они заняты
        // самим зданием.
        if (keepHarvest && grid.free(x, y)) return false;
        int bestX = -1;
        int bestY = -1;
        std::size_t bestLen = static_cast<std::size_t>(-1);
        for (int r = 1; r <= 6 && bestX < 0; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (!grid.free(nx, ny)) continue;
                    std::vector<int> alt = findPath(grid, sx, sy, nx, ny);
                    if (alt.empty()) continue;
                    if (alt.size() < bestLen) {
                        bestLen = alt.size();
                        bestX = nx;
                        bestY = ny;
                        path = std::move(alt);
                    }
                }
            }
        }
        if (bestX < 0) return false;   // рядом тоже некуда
        if (clearWaypoints) u->waypoints.clear();
        u->targetX = bestX;
        u->targetY = bestY;
    } else {
        if (clearWaypoints) u->waypoints.clear();
        u->targetX = x;
        u->targetY = y;
    }

    u->path = std::move(path);
    u->pathIndex = 0;
    u->action = UnitAction::Move;
    u->stuckTicks = 0;
    u->accessRetry = 0;
    return true;
}

// Публичный приказ движения: отменяет добычу (см. moveOrderInternal).
bool orderMove(SimState& state, int unitId, int x, int y) {
    return moveOrderInternal(state, unitId, x, y, false);
}

// 1.5. Оглядывание: стоящий юнит медленно поворачивается.
//
// Логика:
//   * занятый юнит (идёт, бьёт, оживляет) оглядывание сбрасывает;
//   * серия из 1..3 шагов: каждый шаг — поворот на одно направление,
//     случайно влево или вправо, чтобы не было постоянного вращения
//     в одну сторону;
//   * шаг делается раз в 40..70 тиков (0,8..1,4 с) — медленно;
//   * после серии пауза 150..450 тиков (3..9 с) и новая серия.
//
// Позиция не меняется: правится только direction, поэтому занятость
// клетки и маршрут не затрагиваются.
void updateIdleLook(SimState& state) {
    for (UnitState& u : state.units) {
        if (!u.alive) continue;

        const bool busy = (u.action != UnitAction::Idle) || (u.targetId >= 0) ||
                          (u.raiseTargetId >= 0);
        if (busy) {
            u.idleStepsLeft = 0;
            u.idlePause = 0;
            u.idleStep = 0;
            continue;
        }

        if (u.idleStepsLeft > 0) {
            if (++u.idleStep < u.idleStepDelay) continue;
            u.idleStep = 0;
            u.idleStepDelay = kIdleStepMin +
                              randomBelow(state, kIdleStepMax - kIdleStepMin + 1);

            // Случайно в одну или другую сторону: постоянного вращения нет.
            const bool plus = (randomBelow(state, 2) == 0);
            u.direction = plus ? (u.direction + 1) % 8
                               : (u.direction + 7) % 8;

            --u.idleStepsLeft;
            if (u.idleStepsLeft == 0)
                u.idlePause = kIdlePauseMin +
                              randomBelow(state, kIdlePauseMax - kIdlePauseMin + 1);
            continue;
        }

        if (u.idlePause > 0) {
            --u.idlePause;
            continue;
        }

        // Новая серия поворотов.
        u.idleStepsLeft = 1 + randomBelow(state, 3);   // 1..3 шага
        u.idleStep = 0;
        u.idleStepDelay = kIdleStepMin +
                          randomBelow(state, kIdleStepMax - kIdleStepMin + 1);
    }
}

// 2–3. Приказы и движение по запомненному маршруту.
void updateMovement(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.inside) continue;

        // Если юнит оказался в непроходимой клетке — выталкиваем.
        const int curCx = cellOf(u.x);
        const int curCy = cellOf(u.y);
        if (state.grid.width > 0 && state.grid.height > 0 &&
            !state.grid.free(curCx, curCy)) {
            int escX = -1;
            int escY = -1;
            for (int r = 1; r <= 6 && escX < 0; ++r) {
                for (int dy = -r; dy <= r && escX < 0; ++dy) {
                    for (int dx = -r; dx <= r; ++dx) {
                        if (std::abs(dx) != r && std::abs(dy) != r)
                            continue;
                        const int gx = curCx + dx;
                        const int gy = curCy + dy;
                        if (!state.grid.free(gx, gy)) continue;
                        if (enemyInCell(state, gx, gy, u.owner, u.id))
                            continue;
                        escX = gx;
                        escY = gy;
                        break;
                    }
                }
            }
            if (escX >= 0) {
                u.x = cellCenter(escX);
                u.y = cellCenter(escY);
                u.path.clear();
                u.pathIndex = 0;
                u.stuckTicks = 0;
                state.rebuildOccupancy();
                if (u.action == UnitAction::Move && u.targetX >= 0 &&
                    u.targetY >= 0) {
                    const bool keep =
                        (u.harvestX >= 0 || u.buildType >= 0 ||
                         u.repairBuildingId >= 0 ||
                         u.targetBuildingId >= 0);
                    moveOrderInternal(state, u.id, u.targetX, u.targetY,
                                      keep, false);
                }
            }
        }

        if (u.action != UnitAction::Move) continue;

        // Маршрут кончился — приказ выполнен.
        if (u.path.empty() || std::size_t(u.pathIndex) >= u.path.size()) {
            // Вставать в занятую клетку нельзя: если место занято, ищем
            // свободного соседа и идём туда.
            if (u.targetX >= 0 && u.targetY >= 0 &&
                unitAtCell(state, u.targetX, u.targetY, u.id)) {
                int bestX = -1;
                int bestY = -1;
                int bestDist = 1 << 30;
                for (int d = 0; d < kDirCount; ++d) {
                    const int ax = u.targetX + dirDx(d);
                    const int ay = u.targetY + dirDy(d);
                    if (!state.grid.free(ax, ay)) continue;
                    if (unitAtCell(state, ax, ay, u.id)) continue;
                    const int dist = std::abs(ax - cellOf(u.x)) +
                                     std::abs(ay - cellOf(u.y));
                    if (dist < bestDist) { bestDist = dist; bestX = ax; bestY = ay; }
                }
                if (bestX >= 0) {
                    orderMove(state, u.id, bestX, bestY);
                    continue;
                }
            }
            if (u.targetX >= 0 && u.targetY >= 0 &&
                state.grid.free(u.targetX, u.targetY)) {
                const int cx = cellOf(u.x);
                const int cy = cellOf(u.y);
                if (cx == u.targetX && cy == u.targetY) {
                    // Юнит уже внутри целевой клетки — плавно доводим до центра.
                    const int tx = cellCenter(u.targetX);
                    const int ty = cellCenter(u.targetY);
                    if (u.x != tx || u.y != ty) {
                        moveToward(u, u.targetX, u.targetY,
                                   effectiveSpeed(state, content, u),
                                   effectiveDiagSpeed(state, content, u), state);
                        if (u.x != tx || u.y != ty) continue;
                    }
                } else if (std::abs(cx - u.targetX) <= 1 &&
                           std::abs(cy - u.targetY) <= 1 &&
                           !blockingUnitAt(state, u.targetX, u.targetY,
                                           u.owner, u.id)) {
                    // Соседняя клетка при пустом path — шагаем по скорости.
                    moveToward(u, u.targetX, u.targetY,
                               effectiveSpeed(state, content, u),
                               effectiveDiagSpeed(state, content, u), state);
                    if (cellOf(u.x) != u.targetX ||
                        cellOf(u.y) != u.targetY ||
                        u.x != cellCenter(u.targetX) ||
                        u.y != cellCenter(u.targetY))
                        continue;
                }
            }
            // Точка прибытия для стройки — это площадка, а не клетка, в
            // которую надо встать: цель оставляем updateBuild, иначе он
            // видит target = -1 и отменяет стройку на подходе.
            if (u.buildType < 0) {
                u.targetX = -1;
                u.targetY = -1;
            }
            u.path.clear();
            u.pathIndex = 0;
            u.action = UnitAction::Idle;
            while (!u.waypoints.empty()) {
                const auto nextWp = u.waypoints.front();
                u.waypoints.erase(u.waypoints.begin());
                if (moveOrderInternal(state, u.id, nextWp.first,
                                      nextWp.second, false, false))
                    break;
            }
            if (u.action == UnitAction::Move) continue;
            if (u.stance == UnitStance::MoveOnly &&
                u.revertMoveOnlyOnArrive) {
                u.stance = UnitStance::Normal;
                u.revertMoveOnlyOnArrive = false;
            }
            continue;
        }

        const int nextCellIdx = u.path[std::size_t(u.pathIndex)];
        const int nx = state.grid.unpackX(nextCellIdx);
        const int ny = state.grid.unpackY(nextCellIdx);

        const int cx = cellOf(u.x);
        const int cy = cellOf(u.y);

        // В клетке впереди стоит/работает другой юнит (или враг) — шаг
        // запрещён. Идущие союзники друг друга пропускают.
        const bool enteringNewCell = (nx != cx || ny != cy);
        if (enteringNewCell &&
            blockingUnitAt(state, nx, ny, u.owner, u.id)) {
            const bool blockedByEnemy =
                enemyInCell(state, nx, ny, u.owner, u.id);
            ++u.stuckTicks;
            // Боец упёрся в союзника — сразу отдаём выбор слота бою.
            if (!blockedByEnemy && u.targetId >= 0 && u.stuckTicks > 6) {
                bool bypass = false;
                const int wantX = u.targetX;
                const int wantY = u.targetY;
                if (wantX >= 0 && wantY >= 0 &&
                    moveOrderInternal(state, u.id, wantX, wantY, false,
                                      false)) {
                    // moveOrderInternal не учитывает юнитов в сетке: если
                    // новый маршрут снова идёт через того же союзника или
                    // цель подменена соседней клеткой, обхода нет — ждём.
                    if (u.targetX == wantX && u.targetY == wantY) {
                        const int blockedIdx = state.grid.pack(nx, ny);
                        bypass = true;
                        for (int cell : u.path) {
                            if (cell == blockedIdx) {
                                bypass = false;
                                break;
                            }
                        }
                    }
                }
                if (bypass) {
                    u.stuckTicks = 0;
                    continue;
                }
                u.stuckTicks = 0;
                if (state.grid.free(cx, cy)) snapToCellCenter(u);
                u.targetX = -1;
                u.targetY = -1;
                u.path.clear();
                u.pathIndex = 0;
                u.action = UnitAction::Idle;
                // Проход забит своими: ждём, а не перезапускаем orderMove
                // на следующем тике (иначе воин дёргается каждые 7 тиков).
                u.timer = 15;
                continue;
            }
            if (u.stuckTicks > 15) {
                // Рабочий с активным приказом добычи/доставки не должен
                // пересчитывать A* каждые 16 тиков: уходим в ожидание с
                // backoff, приказ и груз сохраняются.
                if (!blockedByEnemy &&
                    (u.harvestX >= 0 || u.harvestPhase == 2)) {
                    if (state.grid.free(cx, cy)) snapToCellCenter(u);
                    enterAccessWait(u, state.peasantWaitTicks);
                    continue;
                }
                if (u.targetX >= 0 && u.targetY >= 0) {
                    const bool keep = (u.harvestX >= 0 || u.buildType >= 0 ||
                                       u.repairBuildingId >= 0 ||
                                       u.targetBuildingId >= 0);
                    if (moveOrderInternal(state, u.id, u.targetX, u.targetY,
                                          keep, false)) {
                        u.stuckTicks = 0;
                    } else if (!blockedByEnemy && u.stuckTicks <= 100) {
                        // Союзник временно перекрыл узкий проход — ждём.
                        u.stuckTicks = 16;
                    } else {
                        u.stuckTicks = 0;
                        if (state.grid.free(cx, cy)) snapToCellCenter(u);
                        u.targetX = -1;
                        u.targetY = -1;
                        u.path.clear();
                        u.pathIndex = 0;
                        u.action = UnitAction::Idle;
                    }
                }
            }
            continue;
        }
        if (cx == nx && cy == ny) {
            ++u.pathIndex;
            continue;
        }

        // Сравниваем обе координаты: при диагональном шаге x+y не меняется,
        // и проверка суммы ошибочно считала движение залипанием.
        const int beforeX = u.x;
        const int beforeY = u.y;
        moveToward(u, nx, ny, effectiveSpeed(state, content, u),
                   effectiveDiagSpeed(state, content, u), state);
        if (cellOf(u.x) != cx || cellOf(u.y) != cy) {
            state.rebuildOccupancy();
        }
        if (u.x == beforeX && u.y == beforeY) {
            ++u.stuckTicks;
            // Если сглаженный отрезок упёрся в угол препятствия — перестраиваем
            // маршрут на 4-м тике, не дожидаясь паузы в 50 тиков (1 сек).
            if (u.stuckTicks == 4 && u.targetX >= 0 && u.targetY >= 0) {
                const bool keep = (u.harvestX >= 0 || u.buildType >= 0 ||
                                   u.repairBuildingId >= 0 ||
                                   u.targetBuildingId >= 0);
                if (moveOrderInternal(state, u.id, u.targetX, u.targetY,
                                      keep, false)) {
                    u.stuckTicks = 5;
                    continue;
                }
            }
            // Не сдвинулись: считаем залипание и через 50 тиков бросаем.
            if (u.stuckTicks > 50) {
                if (state.grid.free(cx, cy)) snapToCellCenter(u);
                u.targetX = -1;
                u.targetY = -1;
                u.path.clear();
                u.pathIndex = 0;
                u.action = UnitAction::Idle;
                u.stuckTicks = 0;
            }
        } else {
            u.stuckTicks = 0;
        }
    }
}

}  // namespace br
