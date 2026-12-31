// core/sim_move — движение, маршруты и оглядывание: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/path.h.
#include "core/sim_internal.h"

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

#include "core/group.h"

namespace br {

namespace {

int pathCellLength(const SimState& state, const std::vector<int>& path,
                   int sx, int sy);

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
        u.movedThisTick = true;
    } else {
        ++u.stuckTicks;
    }
}

// Занята ли клетка юнитом, через которого нельзя пройти.
//
// Идущие союзники друг друга пропускают; стоящие/работающие союзники и любые
// враги блокируют клетку. Спрятанные в шахте рабочие не занимают карту.
bool blockingUnitAt(const SimState& state, int x, int y, int owner,
                    int ignoreId, bool blockMovingAllies = false) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.inside || u.id == ignoreId) continue;
        bool passable = false;
        if (u.owner == owner && u.action == UnitAction::Move &&
            !blockMovingAllies)
            passable = true;
        // Настройка «пропускать ожидающих»: союзник, который стоит в
        // ожидании доступа с активным приказом добычи/доставки, не
        // считается стеной. Иначе очередь из ожидающих запирает проход.
        if (!passable && u.owner == owner && state.peasantPassWaiting &&
            owner == state.playerSide && u.action == UnitAction::Idle &&
            u.timer > 0 &&
            (u.harvestX >= 0 || u.harvestPhase == 2))
            passable = true;
        if (passable) continue;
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

// Ближайшая к (tx,ty) клетка, достижимая из (sx,sy) по данной сетке.
// Сначала предпочитаются свободные для остановки клетки (без юнитов),
// затем — любые проходимые. Нужна для приказа в недостижимую/занятую цель.
bool nearestReachableStop(const SimState& state, const PathGrid& grid,
                          int sx, int sy, int tx, int ty, int ignoreId,
                          int& outX, int& outY, int maxPath = -1) {
    const int w = grid.width;
    const int h = grid.height;
    if (w <= 0 || h <= 0 || sx < 0 || sy < 0 || sx >= w || sy >= h ||
        !grid.free(sx, sy))
        return false;
    std::vector<int> dist(std::size_t(w) * std::size_t(h), -1);
    const int start = grid.pack(sx, sy);
    dist[std::size_t(start)] = 0;
    std::vector<int> queue;
    queue.push_back(start);
    std::size_t head = 0;
    while (head < queue.size()) {
        const int cur = queue[head++];
        const int cx = grid.unpackX(cur);
        const int cy = grid.unpackY(cur);
        const int d = dist[std::size_t(cur)];
        for (int dir = 0; dir < kDirCount; ++dir) {
            const int nx = cx + dirDx(dir);
            const int ny = cy + dirDy(dir);
            if (!grid.free(nx, ny)) continue;
            if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                (!grid.cornerPassable(cx + dirDx(dir), cy) ||
                 !grid.cornerPassable(cx, cy + dirDy(dir))))
                continue;
            const int next = grid.pack(nx, ny);
            if (dist[std::size_t(next)] >= 0) continue;
            dist[std::size_t(next)] = d + 1;
            queue.push_back(next);
        }
    }
    auto choose = [&](bool allowOccupied) -> bool {
        int bestX = -1;
        int bestY = -1;
        int bestCheb = 1 << 30;
        int bestDist = 1 << 30;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const std::size_t idx = std::size_t(y) * std::size_t(w) +
                                        std::size_t(x);
                if (dist[idx] < 0) continue;
                if (maxPath >= 0 && dist[idx] > maxPath) continue;
                if (!allowOccupied && unitAtCell(state, x, y, ignoreId))
                    continue;
                const int cheb = std::max(std::abs(x - tx),
                                          std::abs(y - ty));
                if (cheb < bestCheb ||
                    (cheb == bestCheb && dist[idx] < bestDist)) {
                    bestCheb = cheb;
                    bestDist = dist[idx];
                    bestX = x;
                    bestY = y;
                }
            }
        }
        if (bestX < 0) return false;
        outX = bestX;
        outY = bestY;
        return true;
    };
    if (choose(false)) return true;
    return choose(true);
}

// Повторный приказ движения не должен отменять активную работу рабочего:
// добычу/доставку (в том числе с грузом), стройку, ремонт или атаку здания.
bool workOrderActive(const UnitState& u) {
    return u.harvestX >= 0 || u.harvestPhase != 0 ||
           isCarryingCargo(u) || u.carryKind >= 0 || u.carryAmount > 0 ||
           u.buildType >= 0 || u.repairBuildingId >= 0 ||
           u.targetBuildingId >= 0;
}

// Повторный приказ движения с сохранением признака группового приказа.
bool reissueMove(SimState& state, UnitState& u, int x, int y, bool keep,
                 bool clearWaypoints) {
    const bool group = u.groupMove;
    const int squad = u.squadId;
    const bool ok = moveOrderInternal(state, u.id, x, y, keep, clearWaypoints,
                                      nullptr, group);
    if (UnitState* now = state.findUnit(u.id); now && group) {
        now->groupMove = true;
        now->squadId = squad;
    }
    return ok;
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
                       bool keepHarvest, bool clearWaypoints,
                       const std::vector<int>* passableIds,
                       bool keepGroupMembership, bool playerOrder,
                       bool releaseBuildOrder) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;
    // Внешний приказ движения (в том числе группой) отменяет отложенный
    // ручной каст; внутренний маршрут подхода к цели его сохраняет.
    if (playerOrder) cancelPendingSpell(*u);
    // Прямой приказ игрока во время замаха: не прерываем удар, а
    // запоминаем путь до момента, когда удар/выстрел завершится.
    const bool deferStrike =
        playerOrder && u->owner == state.playerSide &&
        u->action == UnitAction::Attack && u->attackPhase == 1 &&
        (u->targetId >= 0 || u->targetBuildingId >= 0 ||
         u->attackCellX >= 0);
    if (!deferStrike) u->queuedMove = false;
    if (playerOrder) {
        u->autoTarget = false;
        u->retaliateId = -1;
    }
    const bool wasGroup = u->groupMove;
    const int wasSquad = u->squadId;
    // Для группового планирования союзники своей группы считаются
    // проходимыми, поэтому сглаживание маршрута может «перепрыгнуть»
    // стоящего участника. Идём по сырым клеткам — тогда остановка у
    // стоящего союзника обрабатывается пошагово.
    const bool rawPath = keepGroupMembership && wasGroup;
    if (!keepGroupMembership) {
        // Одиночный приказ выводит юнита из группы; внутренние приказы
        // группового заказа (подход в атаке, перестройка маршрута) её
        // сохраняют.
        u->groupMove = false;
        u->squadId = -1;
        u->groupOrderWait = 0;
        u->groupOrderWaitX = -1;
        u->groupOrderWaitY = -1;
        u->groupOrderWaiting = false;
    }
    if (!deferStrike) u->siegeForced = false;
    // Новый приказ движения отменяет добычу: иначе рабочий дойдёт до
    // указанной клетки и сам вернётся к лесу или к шахте.
    if (!keepHarvest) {
        if (u->buildType >= 0) {
            if (releaseBuildOrder) {
                // Внешний новый приказ: передаём заказ помощнику или
                // оставляем заложенную площадку; возврата нет.
                releaseBuildForNewOrder(state, *u);
            } else {
                // Внутренняя прокладка маршрута тем же строителем (например,
                // orderBuild сразу после назначения заказа): заказ не снимаем.
                handoffPrimaryBuilder(
                    state, u->id, u->buildId,
                    (u->buildSiteX >= 0) ? u->buildSiteX : u->targetX,
                    (u->buildSiteY >= 0) ? u->buildSiteY : u->targetY);
            }
        }
        // Ручной приказ движения/атаки снимает ремонт, стройку и
        // приказ по зданию, иначе updateRepair снова «приклеит» юнита.
        u->repairBuildingId = -1;
        u->buildType = -1;
        u->buildId = -1;
        u->buildSiteX = -1;
        u->buildSiteY = -1;
        u->buildTicksLeft = 0;
        u->buildCostPending = false;
        // После возврата/передачи стройки worker может снова получить
        // отложенный старый harvest-цикл из restoreWorkerCargo. Новый ручной
        // приказ всё равно обязан его снять, сохранив сам груз в руках.
        if (u->harvestX >= 0 || u->harvestPhase != 0)
            stopHarvestLoop(state, unitId);
        if (!deferStrike) {
            u->targetBuildingId = -1;
            u->attackPhase = 0;
            u->attackTicksLeft = 0;
        }
    }

    const int sx = cellOf(u->x);
    const int sy = cellOf(u->y);
    // Юнит из повреждённых данных мог оказаться вне карты. Доступ к сетке
    // по sy*width+sx в этом случае пишет за границу вектора.
    if (sx < 0 || sy < 0 || sx >= state.grid.width ||
        sy >= state.grid.height)
        return false;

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
        if (deferStrike) {
            u->queuedMove = true;
        } else {
            u->action = UnitAction::Idle;
        }
        u->accessRetry = 0;
        return true;
    }

    // Маршрут считается по сетке, где клетки врагов закрыты жёстко, а
    // стоящие/работающие свои — «мягко»: в них войти нельзя, но диагональный
    // шаг может пройти через угол. Идущие свои (и участники группы при
    // планировании) проходимы. Копируем базовую сетку в переиспользуемый
    // буфер без новой аллокации вектора на каждый приказ движения.
    auto fillOrderGrid = [&](PathGrid& target, bool playerUnitsPassable) {
        target.width = state.grid.width;
        target.height = state.grid.height;
        target.blocked = state.grid.blocked;
        for (const UnitState& other : state.units) {
            if (!other.alive || other.inside || other.id == u->id) continue;
            // Резервная сетка боевого ИИ: заслон игрока считается
            // проходимым только для планирования. Фактический шаг всё
            // равно запрещён в занятую врагом клетку.
            if (playerUnitsPassable && other.owner == state.playerSide)
                continue;
            // Своих пропускаем только на ходу: стоящий/работающий занимает
            // клетку и должен обходиться.
            bool passable = (other.action == UnitAction::Move);
            if (!passable && passableIds) {
                for (int id : *passableIds)
                    if (id == other.id) {
                        passable = true;
                        break;
                    }
            }
            // Участники той же группы при планировании считаются
            // проходимыми: в пути они идут вместе. Если такой союзник стоит
            // и мешает шагу, updateMovement включит ограниченный обход/
            // ожидание приказа.
            if (!passable && keepGroupMembership && wasGroup && wasSquad >= 0 &&
                other.owner == u->owner && other.groupMove &&
                other.squadId == wasSquad)
                passable = true;
            const bool ally = (other.owner == u->owner);
            if (ally && passable)
                continue;
            const int ox = cellOf(other.x);
            const int oy = cellOf(other.y);
            if (ox < 0 || oy < 0 || ox >= target.width || oy >= target.height)
                continue;
            // Стоящий союзник — мягкое препятствие: в его клетку нельзя, но
            // диагональный шаг может пройти через угол. Враг — жёсткое.
            if (ally) target.blockAlly(ox, oy);
            else target.blockHard(ox, oy);
        }
        // Своя клетка всегда свободна для выхода: юнит должен покинуть её,
        // даже если там же стоит другой юнит той же стороны. Иначе двое,
        // вставшие на одну клетку (например, у одного дерева), блокируют
        // друг другу точку отправления, и findPath сразу возвращает пустой
        // маршрут — отряд «замирает» на месте.
        target.blocked[std::size_t(sy) * std::size_t(target.width) +
                       std::size_t(sx)] = 0;
    };
    PathGrid& grid = state.moveScratchGrid_;
    fillOrderGrid(grid, false);
    std::vector<int> path = findPath(grid, sx, sy, x, y, !rawPath);
    PathGrid altGrid;
    bool altBuilt = false;
    auto ensureAltGrid = [&]() -> PathGrid& {
        if (!altBuilt) {
            fillOrderGrid(altGrid, true);
            altBuilt = true;
        }
        return altGrid;
    };

    // Боевой ИИ: если обход заслона длиннее маршрута через войска игрока
    // более чем на 20 клеток (или обхода нет), разрешаем планировать
    // маршрут сквозь них. Это только план: реальный шаг по-прежнему
    // запрещён в занятую врагом клетку, и юнит вступает в бой с заслоном.
    const bool aiCombat =
        state.playerSide >= 0 && u->owner != state.playerSide &&
        u->owner != 2 &&
        !(int(u->aiRole) >= 10 && int(u->aiRole) <= 17) &&
        u->aiRole != AiRole::Lumberjack &&
        u->aiRole != AiRole::Miner &&
        u->aiRole != AiRole::Builder;
    if (aiCombat) {
        const int normalLen =
            path.empty() ? -1 : pathCellLength(state, path, sx, sy);
        if (path.empty() || normalLen > 20) {
            PathGrid& ag = ensureAltGrid();
            std::vector<int> alt = findPath(ag, sx, sy, x, y, !rawPath);
            if (!alt.empty()) {
                const int altLen = pathCellLength(state, alt, sx, sy);
                if (path.empty() || normalLen > altLen + 20)
                    path = std::move(alt);
            }
        }
    }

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
        bool nearestFound = false;
        // Приказ игрока в недостижимую или занятую цель: подходим к
        // ближайшей достижимой клетке, а не ограничиваемся кольцом 6.
        if (!keepHarvest && u->owner == state.playerSide) {
            int nx = -1;
            int ny = -1;
            if (nearestReachableStop(state, grid, sx, sy, x, y, u->id, nx,
                                     ny)) {
                if (nx == sx && ny == sy) {
                    if (clearWaypoints) u->waypoints.clear();
                    u->targetX = sx;
                    u->targetY = sy;
                    u->path.clear();
                    u->pathIndex = 0;
                    u->stuckTicks = 0;
                    u->action = UnitAction::Idle;
                    u->accessRetry = 0;
                    return true;
                }
                std::vector<int> alt =
                    findPath(grid, sx, sy, nx, ny, !rawPath);
                if (!alt.empty()) {
                    path = std::move(alt);
                    bestX = nx;
                    bestY = ny;
                    nearestFound = true;
                }
            }
        }
        std::size_t bestLen = static_cast<std::size_t>(-1);
        for (int r = 1; r <= 6 && bestX < 0 && !nearestFound; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (!grid.free(nx, ny)) continue;
                    std::vector<int> alt =
                        findPath(grid, sx, sy, nx, ny, !rawPath);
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
        // Цель может быть непроходимой (центр здания): точный маршрут к ней
        // не строится, поэтому резервную сетку нужно применить и к обходу
        // вокруг цели. Иначе ИИ с целью-зданием не проходит заслон игрока:
        // fallback ниже считается только по обычной сетке.
        if (aiCombat) {
            PathGrid& ag = ensureAltGrid();
            int altX = -1;
            int altY = -1;
            std::size_t altBestLen = static_cast<std::size_t>(-1);
            std::vector<int> altFallback;
            for (int r = 1; r <= 6 && altX < 0; ++r) {
                for (int dy = -r; dy <= r; ++dy) {
                    for (int dx = -r; dx <= r; ++dx) {
                        if (std::abs(dx) != r && std::abs(dy) != r) continue;
                        const int nx = x + dx;
                        const int ny = y + dy;
                        if (!ag.free(nx, ny)) continue;
                        std::vector<int> alt =
                            findPath(ag, sx, sy, nx, ny, !rawPath);
                        if (alt.empty()) continue;
                        if (alt.size() < altBestLen) {
                            altBestLen = alt.size();
                            altX = nx;
                            altY = ny;
                            altFallback = std::move(alt);
                        }
                    }
                }
            }
            if (altX >= 0) {
                const int normalLen =
                    bestX < 0 ? -1 : pathCellLength(state, path, sx, sy);
                const int altLen = pathCellLength(state, altFallback, sx, sy);
                if (bestX < 0 || normalLen > altLen + 20) {
                    bestX = altX;
                    bestY = altY;
                    path = std::move(altFallback);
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
    if (deferStrike) {
        // action остаётся Attack: удар завершится в updateCombat/...,
        // после чего юнит перейдёт к этому маршруту.
        u->queuedMove = true;
    } else {
        if (playerOrder) {
            u->targetId = -1;
            u->targetBuildingId = -1;
            u->attackCellX = -1;
            u->attackCellY = -1;
            u->attackPhase = 0;
            u->attackTicksLeft = 0;
            u->autoTarget = false;
        }
        u->action = UnitAction::Move;
    }
    u->stuckTicks = 0;
    u->accessRetry = 0;
    return true;
}

// Публичный приказ движения: отменяет добычу (см. moveOrderInternal).
bool orderMove(SimState& state, int unitId, int x, int y, bool playerOrder,
               const Content* /*content*/) {
    if (playerOrder) {
        if (UnitState* u = state.findUnit(unitId)) {
            u->groupTargetId = -1;
            u->groupSlotX = -1;
            u->groupSlotY = -1;
        }
    }
    return moveOrderInternal(state, unitId, x, y, false, true, nullptr, false,
                             playerOrder, true);
}

namespace {

bool unitHasActiveOrderForQueue(const UnitState& u) {
    return !u.waypoints.empty() || u.action != UnitAction::Idle ||
           u.repairBuildingId >= 0 || u.buildType >= 0 || u.buildId >= 0 ||
           u.harvestX >= 0 || u.targetId >= 0 || u.targetBuildingId >= 0 ||
           u.raiseTargetId >= 0 || u.queuedMove;
}

bool isWorkerForQueue(const Content& content, const UnitState& u) {
    const UnitSprite* sp = content.catalog.byId(u.type);
    return sp && sp->role == "worker";
}

}  // namespace

bool advanceQueuedOrder(SimState& state, const Content& content, UnitState& u,
                        const FogState* fog) {
    while (!u.waypoints.empty()) {
        const QueuedOrder order = u.waypoints.front();
        u.waypoints.erase(u.waypoints.begin());
        bool started = false;
        if (order.kind == QueuedOrder::Repair) {
            started = orderRepair(state, content, u.id, order.buildingId);
        } else if (order.kind == QueuedOrder::HarvestMine) {
            started = orderHarvestAt(state, content, u.id, order.x, order.y,
                                     true, fog, true);
        } else {
            started = moveOrderInternal(state, u.id, order.x, order.y, false,
                                        false, nullptr, u.groupMove);
        }
        if (started) return true;
    }
    return false;
}

bool queueMoveOrder(SimState& state, int unitId, int x, int y) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;
    if (!unitHasActiveOrderForQueue(*u))
        return orderMove(state, unitId, x, y, true);
    u->waypoints.emplace_back(x, y);
    return true;
}

bool queueRepairOrder(SimState& state, const Content& content, int unitId,
                      int buildingId) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive || !isWorkerForQueue(content, *u)) return false;
    const BuildingState* b = state.findBuilding(buildingId);
    if (!b || !b->alive || b->owner != u->owner) return false;
    const BuildingInfo* info = content.rules.building(b->type);
    if (!info || info->key == "mine") return false;
    if (!unitHasActiveOrderForQueue(*u))
        return orderRepair(state, content, unitId, buildingId);
    u->waypoints.emplace_back(0, 0, QueuedOrder::Repair, buildingId);
    return true;
}

bool queueHarvestMineOrder(SimState& state, const Content& content,
                           int unitId, int cellX, int cellY,
                           const FogState* fog) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive || !isWorkerForQueue(content, *u)) return false;
    if (cellX < 0 || cellY < 0 || cellX >= content.map.width ||
        cellY >= content.map.height ||
        !isMineTile(content, content.map, cellX, cellY))
        return false;
    if (!unitHasActiveOrderForQueue(*u))
        return orderHarvestAt(state, content, unitId, cellX, cellY, true, fog,
                              true);
    u->waypoints.emplace_back(cellX, cellY, QueuedOrder::HarvestMine);
    return true;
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
    if (!state.idleLookEnabled) return;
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

namespace {

constexpr int kGroupWaitRetryTicks = 15;

// Есть ли в клетке союзник из той же группы приказов.
bool isGroupMateAt(const SimState& state, const UnitState& unit, int x, int y) {
    if (!unit.groupMove || unit.squadId < 0) return false;
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == unit.id) continue;
        if (other.owner != unit.owner || !other.groupMove ||
            other.squadId != unit.squadId)
            continue;
        if (other.x / kCellUnits == x && other.y / kCellUnits == y)
            return true;
    }
    return false;
}

// Стоит ли в клетке союзник из той же группы приказов (не идущий).
bool isGroupMateStandingAt(const SimState& state, const UnitState& unit,
                           int x, int y) {
    if (!unit.groupMove || unit.squadId < 0) return false;
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == unit.id) continue;
        if (other.owner != unit.owner || !other.groupMove ||
            other.squadId != unit.squadId)
            continue;
        if (other.action == UnitAction::Move) continue;
        if (other.x / kCellUnits == x && other.y / kCellUnits == y)
            return true;
    }
    return false;
}

// Сетка для планирования маршрута: группа своих либо проходима (идём
// вместе), либо считается временным препятствием (обход).
PathGrid buildMoveGrid(const SimState& state, const UnitState& unit,
                       bool groupMatesPassable) {
    PathGrid grid = state.grid;
    const int sx = cellOf(unit.x);
    const int sy = cellOf(unit.y);
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.id == unit.id) continue;
        bool passable = (other.action == UnitAction::Move);
        if (!passable && groupMatesPassable && unit.groupMove &&
            unit.squadId >= 0 && other.owner == unit.owner &&
            other.groupMove && other.squadId == unit.squadId)
            passable = true;
        const bool ally = (other.owner == unit.owner);
        if (ally && passable) continue;
        const int ox = cellOf(other.x);
        const int oy = cellOf(other.y);
        if (ox < 0 || oy < 0 || ox >= grid.width || oy >= grid.height) continue;
        if (ally) grid.blockAlly(ox, oy);
        else grid.blockHard(ox, oy);
    }
    if (grid.free(sx, sy))
        grid.blocked[std::size_t(sy) * std::size_t(grid.width) +
                     std::size_t(sx)] = 0;
    return grid;
}

// Длина маршрута в клетках (диагональ — один шаг).
int pathCellLength(const SimState& state, const std::vector<int>& path,
                   int sx, int sy) {
    int len = 0;
    int px = sx;
    int py = sy;
    for (int cell : path) {
        const int cx = state.grid.unpackX(cell);
        const int cy = state.grid.unpackY(cell);
        len += std::max(std::abs(cx - px), std::abs(cy - py));
        px = cx;
        py = cy;
    }
    return len;
}

void adoptMovePath(const SimState& state, UnitState& u,
                   const std::vector<int>& path) {
    if (path.empty()) return;
    u.path = path;
    u.pathIndex = 0;
    u.action = UnitAction::Move;
    u.stuckTicks = 0;
    u.targetX = state.grid.unpackX(path.back());
    u.targetY = state.grid.unpackY(path.back());
}

// Истекло время ожидания группового приказа: вместо простого снятия
// приказа подходим к ближайшей достижимой клетке к исходной цели — но не
// дальше предела обхода (groupMaxDetour; при запрете обхода — 0 клеток).
bool tryGroupTimeoutApproach(SimState& state, UnitState& u) {
    if (u.groupOrderWaitX < 0 || u.groupOrderWaitY < 0) return false;
    const int sx = cellOf(u.x);
    const int sy = cellOf(u.y);
    const PathGrid grid = buildMoveGrid(state, u, false);
    const int limit = state.groupAllowDetour ? state.groupMaxDetour : 0;
    int nx = -1;
    int ny = -1;
    if (!nearestReachableStop(state, grid, sx, sy, u.groupOrderWaitX,
                              u.groupOrderWaitY, u.id, nx, ny, limit))
        return false;
    if (nx == sx && ny == sy) return false;
    const std::vector<int> path = findPath(grid, sx, sy, nx, ny, false);
    if (path.empty()) return false;
    u.targetId = -1;
    u.targetBuildingId = -1;
    u.autoTarget = false;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.waypoints.clear();
    u.groupOrderWait = 0;
    u.groupOrderWaitX = -1;
    u.groupOrderWaitY = -1;
    u.groupOrderWaiting = false;
    u.targetX = nx;
    u.targetY = ny;
    u.path = path;
    u.pathIndex = 0;
    u.action = UnitAction::Move;
    u.stuckTicks = 0;
    u.timer = 0;
    return true;
}

// Обход стоящих союзников своей группы. Разрешён, только если включён в
// настройках и общий маршрут от текущей клетки до цели не длиннее лимита.
bool tryGroupBypass(SimState& state, UnitState& u, int gx, int gy) {
    if (!state.groupAllowDetour) return false;
    if (gx < 0 || gy < 0) return false;
    const int sx = cellOf(u.x);
    const int sy = cellOf(u.y);
    const PathGrid grid = buildMoveGrid(state, u, false);
    const std::vector<int> path = findPath(grid, sx, sy, gx, gy, false);
    if (path.empty()) return false;
    if (pathCellLength(state, path, sx, sy) > state.groupMaxDetour)
        return false;
    adoptMovePath(state, u, path);
    return true;
}

// Возврат из ожидания: если первый шаг свободен — идём по кратчайшему
// групповому маршруту; если его закрывает стоящий союзник группы — пробуем
// ограниченный обход.
bool tryGroupDirectResume(SimState& state, UnitState& u, int gx, int gy) {
    if (gx < 0 || gy < 0) return false;
    const int sx = cellOf(u.x);
    const int sy = cellOf(u.y);
    if (sx == gx && sy == gy) {
        u.targetX = -1;
        u.targetY = -1;
        u.path.clear();
        u.pathIndex = 0;
        u.action = UnitAction::Idle;
        u.stuckTicks = 0;
        u.groupOrderWait = 0;
        u.groupOrderWaitX = -1;
        u.groupOrderWaitY = -1;
        u.groupOrderWaiting = false;
        return true;
    }
    const PathGrid grid = buildMoveGrid(state, u, true);
    const std::vector<int> path = findPath(grid, sx, sy, gx, gy, false);
    if (path.empty()) return false;
    const int fx = state.grid.unpackX(path.front());
    const int fy = state.grid.unpackY(path.front());
    if (isGroupMateStandingAt(state, u, fx, fy))
        return tryGroupBypass(state, u, gx, gy);
    adoptMovePath(state, u, path);
    return true;
}

void enterGroupWait(SimState& state, UnitState& u) {
    if (u.targetX >= 0 && u.targetY >= 0) {
        u.groupOrderWaitX = u.targetX;
        u.groupOrderWaitY = u.targetY;
    }
    if (u.groupOrderWait <= 0)
        u.groupOrderWait = std::max(1, state.groupWaitTicks);
    u.groupOrderWaiting = true;
    u.path.clear();
    u.pathIndex = 0;
    u.targetX = -1;
    u.targetY = -1;
    u.action = UnitAction::Idle;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.stuckTicks = 0;
    u.timer = kGroupWaitRetryTicks;
    if (state.grid.free(cellOf(u.x), cellOf(u.y))) snapToCellCenter(u);
}

void dropGroupOrder(const SimState& state, UnitState& u) {
    u.targetX = -1;
    u.targetY = -1;
    u.path.clear();
    u.pathIndex = 0;
    u.waypoints.clear();
    u.targetId = -1;
    u.targetBuildingId = -1;
    u.autoTarget = false;
    u.siegeForced = false;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    settleToCellCenter(state, u);
    u.action = UnitAction::Idle;
    u.stuckTicks = 0;
    u.timer = 15;
    u.groupOrderWait = 0;
    u.groupOrderWaitX = -1;
    u.groupOrderWaitY = -1;
    u.groupOrderWaiting = false;
}

}  // namespace

namespace {

bool aiUnitCanYield(const UnitState& b, int owner) {
    if (!b.alive || b.inside || b.owner != owner || b.owner == 2)
        return false;
    if (b.action != UnitAction::Idle) return false;
    // Явная стойка «Держать»/«Охранять» и активная работа не прерываются.
    if (b.stance == UnitStance::Hold || b.stance == UnitStance::Guard)
        return false;
    if (!b.waypoints.empty() || b.harvestX >= 0 || b.harvestPhase == 2 ||
        b.buildType >= 0 || b.repairBuildingId >= 0 || b.targetId >= 0 ||
        b.targetBuildingId >= 0 || b.raiseTargetId >= 0 || b.queuedMove)
        return false;
    return true;
}

}  // namespace

bool requestAiAllyYield(SimState& state, UnitState& requester,
                        int goalX, int goalY) {
    if (!requester.alive || requester.inside || requester.owner == 2)
        return false;
    if (state.playerSide >= 0 && requester.owner == state.playerSide)
        return false;
    if (state.grid.width <= 0 || state.grid.height <= 0) return false;
    const int sx = cellOf(requester.x);
    const int sy = cellOf(requester.y);
    if (sx < 0 || sy < 0 || sx >= state.grid.width ||
        sy >= state.grid.height)
        return false;
    // Маршрут по одной местности: юниты в state.grid не входят. Если он
    // существует, значит именно союзник(и) на пути мешают обычному A*.
    const std::vector<int> terrain =
        findPath(state.grid, sx, sy, goalX, goalY);
    if (terrain.empty()) return false;
    UnitState* blocker = nullptr;
    for (int packed : terrain) {
        const int x = state.grid.unpackX(packed);
        const int y = state.grid.unpackY(packed);
        if (x == sx && y == sy) continue;
        bool found = false;
        for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
             idx = state.nextUnitInCell(idx)) {
            UnitState& other = state.units[std::size_t(idx)];
            if (!other.alive || other.inside || other.id == requester.id)
                continue;
            if (other.owner != requester.owner) return false;
            blocker = &other;
            found = true;
            break;
        }
        if (found) break;
    }
    if (!blocker || !aiUnitCanYield(*blocker, requester.owner))
        return false;

    const int bx = cellOf(blocker->x);
    const int by = cellOf(blocker->y);
    const int blockerId = blocker->id;
    int bestX = -1;
    int bestY = -1;
    int bestDist = 1 << 30;
    auto onTerrainPath = [&](int x, int y) {
        const int packed = state.grid.pack(x, y);
        for (int cell : terrain)
            if (cell == packed) return true;
        return false;
    };
    for (int r = 1; r <= 4 && bestX < 0; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
                const int nx = bx + dx;
                const int ny = by + dy;
                if (nx < 0 || ny < 0 || nx >= state.grid.width ||
                    ny >= state.grid.height)
                    continue;
                if (!state.grid.free(nx, ny)) continue;
                if (nx == sx && ny == sy) continue;
                if (onTerrainPath(nx, ny)) continue;
                bool occupied = false;
                for (const UnitState& other : state.units) {
                    if (!other.alive || other.inside ||
                        other.id == blockerId)
                        continue;
                    if (cellOf(other.x) == nx && cellOf(other.y) == ny) {
                        occupied = true;
                        break;
                    }
                }
                if (occupied) continue;
                const int d = r;
                if (d < bestDist) {
                    bestDist = d;
                    bestX = nx;
                    bestY = ny;
                }
            }
        }
    }
    if (bestX < 0) return false;
    if (!orderMove(state, blockerId, bestX, bestY)) return false;
    if (UnitState* moved = state.findUnit(blockerId)) {
        // Не даём охраннику/роли вернуться на пост, пока проситель идёт.
        moved->makeWayTicks = 60;
    }
    return true;
}

// 2–3. Приказы и движение по запомненному маршруту.
void updateMovement(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        u.movedThisTick = false;
        if (!u.alive || u.inside) continue;

        // Ожидание группового приказа из-за стоящего союзника своей
        // группы: до истечения бюджета периодически пробуем продолжить,
        // после — снимаем приказ целиком.
        if (u.groupOrderWaiting) {
            // Другой приказ уже сменил действие или цель движения —
            // старое ожидание к нему не относится и не должно его тормозить.
            if (u.action != UnitAction::Idle || !u.path.empty() ||
                u.targetX >= 0 || u.targetY >= 0 || u.raiseTargetId >= 0 ||
                u.harvestX >= 0 || u.buildType >= 0 ||
                u.repairBuildingId >= 0) {
                u.groupOrderWait = 0;
                u.groupOrderWaitX = -1;
                u.groupOrderWaitY = -1;
                u.groupOrderWaiting = false;
            } else {
                // Атакующий с приоритетной целью групповой атаки
                // управляется из updateCombat: сам выбирает слот/другую
                // цель и не должен терять цель по таймауту ожидания.
                // Резервирование клетки (groupOrderWaitX/Y) сохраняется.
                if (u.groupMove && u.groupTargetId >= 0 && !u.autoTarget)
                    continue;
                if (u.groupOrderWait > 0) --u.groupOrderWait;
                if (u.groupOrderWait <= 0) {
                    if (!tryGroupTimeoutApproach(state, u))
                        dropGroupOrder(state, u);
                    continue;
                }
                if (u.timer <= 0) {
                    const bool resumed =
                        tryGroupDirectResume(state, u, u.groupOrderWaitX,
                                             u.groupOrderWaitY);
                    if (resumed)
                        u.groupOrderWaiting = false;
                    else
                        u.timer = kGroupWaitRetryTicks;
                }
                if (u.groupOrderWaiting) continue;
            }
        }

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
                    reissueMove(state, u, u.targetX, u.targetY,
                                workOrderActive(u), false);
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
                if (u.groupMove && u.squadId >= 0 &&
                    isGroupMateAt(state, u, u.targetX, u.targetY)) {
                    // Цель занята участником своей группы. Идущего
                    // немного ждём — он уйдёт; стоящего обрабатываем
                    // групповым ожиданием/обходом, не бросая приказ.
                    if (isGroupMateStandingAt(state, u, u.targetX,
                                              u.targetY)) {
                        enterGroupWait(state, u);
                    } else {
                        ++u.stuckTicks;
                        if (u.stuckTicks >= 15) enterGroupWait(state, u);
                    }
                    continue;
                } else {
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
                        reissueMove(state, u, bestX, bestY,
                                    workOrderActive(u), true);
                        continue;
                    }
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
            settleToCellCenter(state, u);
            u.action = UnitAction::Idle;
            // Прибытие завершает ожидание/бюджет обхода текущего
            // приказа; принадлежность к выделенной группе сохраняется.
            u.groupOrderWait = 0;
            u.groupOrderWaitX = -1;
            u.groupOrderWaitY = -1;
            u.groupOrderWaiting = false;
            // Следующий приказ очереди запускаем только после завершения
            // текущего. Если это была лишь точка подхода к ремонту/добыче
            // (repairBuildingId/harvestX уже заданы), очередь ждёт конца
            // самой работы, а не прибытия.
            if (u.repairBuildingId < 0 && u.buildType < 0 &&
                u.harvestX < 0 && u.targetId < 0 &&
                u.targetBuildingId < 0 && u.raiseTargetId < 0 &&
                u.pendingSpellId < 0)
                advanceQueuedOrder(state, content, u);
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
        const bool targetOccupiedByMate =
            enteringNewCell && u.groupMove && u.squadId >= 0 &&
            u.targetX == nx && u.targetY == ny &&
            isGroupMateAt(state, u, nx, ny);
        // Диагональный шаг между соседними клетками: враг в любой из двух
        // смежных клеток запрещает срез угла, союзник — разрешает.
        const bool diagonalNeighbor =
            std::abs(nx - cx) == 1 && std::abs(ny - cy) == 1;
        const bool enemyInCorner =
            diagonalNeighbor &&
            (enemyInCell(state, nx, cy, u.owner, u.id) ||
             enemyInCell(state, cx, ny, u.owner, u.id));
        if (enteringNewCell &&
            (targetOccupiedByMate || enemyInCorner ||
             blockingUnitAt(state, nx, ny, u.owner, u.id))) {
            const bool blockedByEnemy =
                enemyInCell(state, nx, ny, u.owner, u.id) || enemyInCorner;
            // Стоящий союзник своей группы (выделенные в одном приказе):
            // если это конечная клетка — останавливаемся вплотную; иначе
            // разрешаем только обход в пределах лимита, а при отказе —
            // ждём и через настроенное время снимаем приказ.
            if (!blockedByEnemy && u.groupMove && u.squadId >= 0 &&
                (targetOccupiedByMate ||
                 isGroupMateStandingAt(state, u, nx, ny))) {
                if (u.targetX == nx && u.targetY == ny) {
                    // Клетка остановки занята другим участником группы.
                    // Идущего ждём коротко, стоящего — через общее
                    // групповое ожидание; приказ не снимаем сразу.
                    if (isGroupMateStandingAt(state, u, nx, ny)) {
                        enterGroupWait(state, u);
                    } else {
                        ++u.stuckTicks;
                        if (u.stuckTicks >= 15) enterGroupWait(state, u);
                    }
                    continue;
                }
                if (u.targetX >= 0 && u.targetY >= 0 &&
                    tryGroupBypass(state, u, u.targetX, u.targetY)) {
                    u.stuckTicks = 0;
                    continue;
                }
                enterGroupWait(state, u);
                continue;
            }
            ++u.stuckTicks;
            // Любой ИИ-юнит (не только маг) может попросить стоящего
            // союзника уступить проход. Повторяем редко, чтобы не
            // пересчитывать маршрут каждый тик.
            if (!blockedByEnemy && u.owner != state.playerSide &&
                u.owner != 2 &&
                (u.stuckTicks == 3 || (u.stuckTicks > 3 &&
                                       (u.stuckTicks % 10) == 0))) {
                if (requestAiAllyYield(state, u, u.targetX, u.targetY))
                    u.stuckTicks = 2;
            }
            // Боец упёрся в союзника — пытаемся найти обход или ждём.
            if (!blockedByEnemy && u.targetId >= 0 && u.stuckTicks > 6) {
                bool bypass = false;
                const int wantX = u.targetX;
                const int wantY = u.targetY;
                if (wantX >= 0 && wantY >= 0 &&
                    reissueMove(state, u, wantX, wantY, false, false)) {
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
                    if (reissueMove(state, u, u.targetX, u.targetY,
                                    workOrderActive(u),
                                    false)) {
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
                if (reissueMove(state, u, u.targetX, u.targetY,
                                workOrderActive(u), false)) {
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

namespace {

bool restingForOverlap(const UnitState& u) {
    return u.alive && !u.inside &&
           (u.action == UnitAction::Idle || u.action == UnitAction::Attack);
}

bool canMoveAside(const UnitState& u) {
    if (!restingForOverlap(u)) return false;
    if (u.groupOrderWaiting) return false;
    if (u.makeWayTicks > 0) return false;
    // Охрана и Hold держат свою клетку — их не сдвигаем.
    return u.stance != UnitStance::Guard && u.stance != UnitStance::Hold;
}

bool cellHasOtherUnit(const SimState& state, int x, int y, int selfId) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& other = state.units[std::size_t(idx)];
        if (!other.alive || other.inside || other.id == selfId) continue;
        if (other.x / kCellUnits == x && other.y / kCellUnits == y) return true;
    }
    return false;
}

bool findNearestFreeCell(const SimState& state, int sx, int sy, int selfId,
                         const std::vector<char>& reserved, int& outX,
                         int& outY) {
    const int w = state.grid.width;
    const int h = state.grid.height;
    if (w <= 0 || h <= 0 || sx < 0 || sy < 0 || sx >= w || sy >= h)
        return false;
    std::vector<char> seen(std::size_t(w) * std::size_t(h), 0);
    std::vector<int> queue;
    const int start = state.grid.pack(sx, sy);
    seen[std::size_t(start)] = 1;
    queue.push_back(start);
    std::size_t head = 0;
    while (head < queue.size()) {
        const int cur = queue[head++];
        const int cx = state.grid.unpackX(cur);
        const int cy = state.grid.unpackY(cur);
        if (!(cx == sx && cy == sy)) {
            const std::size_t idx = std::size_t(cy) * std::size_t(w) +
                                    std::size_t(cx);
            if (!reserved[idx] &&
                !cellHasOtherUnit(state, cx, cy, selfId)) {
                outX = cx;
                outY = cy;
                return true;
            }
        }
        for (int dir = 0; dir < kDirCount; ++dir) {
            const int nx = cx + dirDx(dir);
            const int ny = cy + dirDy(dir);
            if (!state.grid.free(nx, ny)) continue;
            if (dirDx(dir) != 0 && dirDy(dir) != 0 &&
                (!state.grid.free(cx + dirDx(dir), cy) ||
                 !state.grid.free(cx, cy + dirDy(dir))))
                continue;
            const int next = state.grid.pack(nx, ny);
            if (seen[std::size_t(next)]) continue;
            seen[std::size_t(next)] = 1;
            queue.push_back(next);
        }
    }
    return false;
}

}  // namespace

void resolveRestingOverlaps(SimState& state) {
    if (state.grid.width <= 0 || state.grid.height <= 0) return;
    state.rebuildOccupancy();
    // В демо-битве стороны игрока нет (playerSide < 0), поэтому правило
    // «один остановившийся юнит на клетку» действует для обеих сторон.
    const bool allSides = state.playerSide < 0;
    std::vector<char> reserved(std::size_t(state.grid.width) *
                                   std::size_t(state.grid.height),
                               0);
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        UnitState& u = state.units[i];
        if ((!allSides && u.owner != state.playerSide) || !canMoveAside(u))
            continue;
        const int cx = cellOf(u.x);
        const int cy = cellOf(u.y);
        bool moveAway = false;
        for (const UnitState& v : state.units) {
            if (&v == &u || !restingForOverlap(v) || v.owner != u.owner)
                continue;
            if (cellOf(v.x) != cx || cellOf(v.y) != cy) continue;
            // Охрана/Hold/ожидающий остаются на месте; иначе остаётся
            // младший id, а остальные расходятся.
            if (!canMoveAside(v) || v.id < u.id) {
                moveAway = true;
                break;
            }
        }
        if (!moveAway) continue;
        int gx = -1;
        int gy = -1;
        if (!findNearestFreeCell(state, cx, cy, u.id, reserved, gx, gy))
            continue;
        // Атакующий юнит отходит, сохраняя цель; после остановки
        // updateCombat снова обработает её.
        const int savedTargetId = u.targetId;
        const int savedTargetBuildingId = u.targetBuildingId;
        const int savedAttackCellX = u.attackCellX;
        const int savedAttackCellY = u.attackCellY;
        const int savedAttackPhase = u.attackPhase;
        const int savedAttackTicks = u.attackTicksLeft;
        const bool savedSiegeForced = u.siegeForced;
        // Отход из-за совпавшей клетки не должен отменять добычу или
        // доставку: иначе груз остаётся в руках, а harvest-цикл уже сброшен.
        // Для рабочего с активным циклом сохраняем harvest-состояние.
        const bool ok = moveOrderInternal(state, u.id, gx, gy,
                                          workOrderActive(u), true,
                                          nullptr, u.groupMove);
        if (UnitState* now = state.findUnit(u.id)) {
            now->targetId = savedTargetId;
            now->targetBuildingId = savedTargetBuildingId;
            now->attackCellX = savedAttackCellX;
            now->attackCellY = savedAttackCellY;
            now->attackPhase = savedAttackPhase;
            now->attackTicksLeft = savedAttackTicks;
            now->siegeForced = savedSiegeForced;
        }
        if (ok)
            reserved[std::size_t(gy) * std::size_t(state.grid.width) +
                     std::size_t(gx)] = 1;
    }
}

}  // namespace br
