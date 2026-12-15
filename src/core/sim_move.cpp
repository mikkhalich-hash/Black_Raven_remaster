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

// Скорость formation-отряда при включённой синхронизации. Ограничение
// включается только когда фронт и арьергард разошлись больше допустимого.
int squadMoveSpeed(const SimState& state, const Content& content,
                   const UnitState& u, bool diagonal) {
    const int own = diagonal ? effectiveDiagSpeed(state, content, u)
                             : effectiveSpeed(state, content, u);
    if (!state.squadSpeedSync || !u.groupMove || u.squadId < 0 ||
        u.stance == UnitStance::MoveOnly)
        return own;
    int slowest = own;
    int minX = u.x / kCellUnits;
    int maxX = minX;
    int minY = u.y / kCellUnits;
    int maxY = minY;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.owner != u.owner ||
            other.squadId != u.squadId || !other.groupMove)
            continue;
        const int speed = diagonal
                              ? effectiveDiagSpeed(state, content, other)
                              : effectiveSpeed(state, content, other);
        if (speed < slowest) slowest = speed;
        const int cx = other.x / kCellUnits;
        const int cy = other.y / kCellUnits;
        minX = std::min(minX, cx);
        maxX = std::max(maxX, cx);
        minY = std::min(minY, cy);
        maxY = std::max(maxY, cy);
    }
    const int stretch = std::max(maxX - minX, maxY - minY);
    return stretch > state.squadMaxStretch ? slowest : own;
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
// Yielding пропускает бойца с более высоким приоритетом, только если клетка
// за уступающим свободна: иначе в одноклеточном коридоре задний боец заходит
// на клетку переднего и остаётся там, упёршись в стену или врага.
bool formationPassBeyondFree(const SimState& state, const UnitState& mover,
                             int x, int y) {
    const int stepX = x - cellOf(mover.x);
    const int stepY = y - cellOf(mover.y);
    if (stepX == 0 && stepY == 0) return false;
    if (std::abs(stepX) > 1 || std::abs(stepY) > 1) return false;
    const int beyondX = x + stepX;
    const int beyondY = y + stepY;
    if (!state.grid.free(beyondX, beyondY)) return false;
    for (int idx = state.firstUnitAtCell(beyondX, beyondY); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.inside || u.id == mover.id) continue;
        // Свои и раньше считались проходимыми: они могут освободить клетку
        // или уйти в свой слот. Проверка нужна против стены и врага, а не
        // против временного союзника — иначе плотный строй запирает сам себя.
        if (u.owner == mover.owner) continue;
        return false;
    }
    return true;
}

bool blockingUnitAt(const SimState& state, int x, int y, int owner,
                    int ignoreId, bool blockMovingAllies = false,
                    int passSquadId = -1, const UnitState* mover = nullptr,
                    const Content* content = nullptr) {
    for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
         idx = state.nextUnitInCell(idx)) {
        const UnitState& u = state.units[std::size_t(idx)];
        if (!u.alive || u.inside || u.id == ignoreId) continue;
        const bool sameSquad =
            passSquadId >= 0 && u.owner == owner && u.squadId == passSquadId;
        bool passable = false;
        if (sameSquad) {
            // Стоящие участники своего formation-отряда не запирают
            // идущих в новый строй; идущие проходимы в режиме развязки.
            if (u.action != UnitAction::Move || !blockMovingAllies)
                passable = true;
        }
        if (!passable && u.owner == owner && u.action == UnitAction::Move &&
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
        // Yielding: управляемый юнит с более высоким приоритетом проходит
        // сквозь движущегося/стоящего союзника, уступающего ему по силе.
        // Приоритет: ближний бой всегда выше, затем сила юнита.
        if (!passable && mover && content &&
            mover->owner == state.playerSide &&
            u.owner == state.playerSide && mover->groupMove &&
            mover->action == UnitAction::Move &&
            (u.action == UnitAction::Move || u.action == UnitAction::Idle)) {
            const bool mieleeMover =
                squadRank(*content, mover->type) == SquadRank::Front;
            const bool mieleeBlocker =
                squadRank(*content, u.type) == SquadRank::Front;
            const int pm = squadFrontStrength(*content, mover->type);
            const int pb = squadFrontStrength(*content, u.type);
            const bool higher =
                (mieleeMover && !mieleeBlocker) ||
                (mieleeMover == mieleeBlocker && pm > pb);
            if (higher && formationPassBeyondFree(state, *mover, x, y))
                passable = true;
        }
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

// Есть ли статический путь (только по карте, без юнитов) к текущей цели
// движения. Нужен, чтобы отличить временный затор своими от стены.
bool staticPathExistsTo(const SimState& state, const UnitState& u) {
    if (u.targetX < 0 || u.targetY < 0) return false;
    const int sx = cellOf(u.x);
    const int sy = cellOf(u.y);
    if (sx == u.targetX && sy == u.targetY) return true;
    return !findPath(state.grid, sx, sy, u.targetX, u.targetY).empty();
}

// Повторный приказ движения с сохранением признака группового приказа:
// moveOrderInternal всегда сбрасывает его в начале.
bool reissueMove(SimState& state, UnitState& u, int x, int y, bool keep,
                 bool clearWaypoints) {
    const bool group = u.groupMove;
    const int squad = u.squadId;
    const bool hold = u.formationHold;
    const int anchorX = u.formationAnchorX;
    const int anchorY = u.formationAnchorY;
    const int slotX = u.formationSlotX;
    const int slotY = u.formationSlotY;
    const int formationTarget = u.formationTargetId;
    std::vector<int> passable;
    if (u.groupMove && u.squadId >= 0) {
        for (const UnitState& other : state.units) {
            if (!other.alive || other.owner != u.owner ||
                other.squadId != u.squadId)
                continue;
            passable.push_back(other.id);
        }
    }
    const bool ok = moveOrderInternal(state, u.id, x, y, keep, clearWaypoints,
                                     &passable);
    if (UnitState* now = state.findUnit(u.id)) {
        now->groupMove = group;
        now->squadId = squad;
        now->formationHold = hold;
        now->formationAnchorX = anchorX;
        now->formationAnchorY = anchorY;
        now->formationSlotX = slotX;
        now->formationSlotY = slotY;
        now->formationTargetId = formationTarget;
    }
    return ok;
}

// Контакт с врагом: formation-отряд фиксирует якорь, но не «закапывается».
// Юниты без своего слота в клетке продолжают стягиваться к назначенным
// слотам вокруг последней точки движения; передние дерутся, дальние ждут
// своей очереди и не ищут обход.
void freezeSquadInternal(SimState& state, UnitState& contact) {
    const int squad = contact.squadId;
    if (squad < 0) {
        contact.formationHold = true;
        if (contact.action == UnitAction::Move) {
            contact.path.clear();
            contact.pathIndex = 0;
            contact.targetX = -1;
            contact.targetY = -1;
            contact.action = UnitAction::Idle;
            contact.stuckTicks = 0;
        }
        contact.timer = 0;
        return;
    }
    std::vector<int> squadIds;
    for (const UnitState& u : state.units)
        if (u.alive && u.squadId == squad)
            squadIds.push_back(u.id);
    for (UnitState& u : state.units) {
        if (!u.alive || u.squadId != squad) continue;
        u.formationHold = true;
        if (u.formationSlotX < 0 || u.formationSlotY < 0) {
            if (u.action == UnitAction::Move) {
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.action = UnitAction::Idle;
                u.stuckTicks = 0;
            }
            u.timer = 0;
            continue;
        }
        const int sx = u.formationSlotX;
        const int sy = u.formationSlotY;
        const int cx = cellOf(u.x);
        const int cy = cellOf(u.y);
        if (cx == sx && cy == sy) {
            if (u.action == UnitAction::Move) {
                u.path.clear();
                u.pathIndex = 0;
                u.targetX = -1;
                u.targetY = -1;
                u.action = UnitAction::Idle;
                u.stuckTicks = 0;
            }
            u.timer = 0;
            continue;
        }
        const int savedTarget = u.targetId;
        const int savedBuilding = u.targetBuildingId;
        const int savedAttackX = u.attackCellX;
        const int savedAttackY = u.attackCellY;
        const bool savedAuto = u.autoTarget;
        const int savedAnchorX = u.formationAnchorX;
        const int savedAnchorY = u.formationAnchorY;
        const int savedSlotX = u.formationSlotX;
        const int savedSlotY = u.formationSlotY;
        const int savedFormationTarget = u.formationTargetId;
        moveOrderInternal(state, u.id, sx, sy, false, true, &squadIds);
        if (UnitState* now = state.findUnit(u.id)) {
            now->groupMove = true;
            now->squadId = squad;
            now->formationHold = true;
            now->targetId = savedTarget;
            now->targetBuildingId = savedBuilding;
            now->attackCellX = savedAttackX;
            now->attackCellY = savedAttackY;
            now->autoTarget = savedAuto;
            now->formationAnchorX = savedAnchorX;
            now->formationAnchorY = savedAnchorY;
            now->formationSlotX = savedSlotX;
            now->formationSlotY = savedSlotY;
            now->formationTargetId = savedFormationTarget;
        }
    }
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

void freezeSquadAtContact(SimState& state, const UnitState& contact) {
    for (UnitState& u : state.units)
        if (u.id == contact.id && u.alive) {
            freezeSquadInternal(state, u);
            return;
        }
}

// Приказ движения. keepHarvest=true используют добыча и охрана: шаг к
// источнику или складу не должен отменять сам приказ добычи.
bool moveOrderInternal(SimState& state, int unitId, int x, int y,
                       bool keepHarvest, bool clearWaypoints,
                       const std::vector<int>* passableIds) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;
    // Любой новый приказ движения по умолчанию снимает признак группового
    // приказа; orderGroupMove выставляет его обратно после успешной выдачи.
    u->groupMove = false;
    u->squadId = -1;
    u->formationHold = false;
    u->formationAnchorX = -1;
    u->formationAnchorY = -1;
    u->formationSlotX = -1;
    u->formationSlotY = -1;
    u->formationTargetId = -1;
    u->targetReachTargetId = -1;
    u->targetReachState = 0;
    u->siegeForced = false;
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
        bool passable = (other.action == UnitAction::Move);
        if (!passable && passableIds) {
            for (int id : *passableIds)
                if (id == other.id) {
                    passable = true;
                    break;
                }
        }
        if (other.owner == u->owner && passable)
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
    const bool ok = moveOrderInternal(state, unitId, x, y, false);
    if (UnitState* u = state.findUnit(unitId)) clearGroupAttackOrder(*u);
    return ok;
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

// 2–3. Приказы и движение по запомненному маршруту.
void updateMovement(SimState& state, const Content& content) {
    for (UnitState& u : state.units) {
        u.movedThisTick = false;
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
                    reissueMove(state, u, u.targetX, u.targetY, keep, false);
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
                if (u.groupMove) {
                    // Formation-приказ: ждём, пока назначенный слот
                    // освободится, не подменяем цель соседней клеткой и не
                    // считаем приказ выполненным раньше времени.
                    bool inWeaponRange = false;
                    if (u.targetId >= 0) {
                        if (const UnitState* foe = state.findUnit(u.targetId);
                            foe && foe->alive && !foe->inside) {
                            const int range =
                                std::max(1, attackRangeCells(content, u.type));
                            const int d = std::max(
                                std::abs(cellOf(u.x) - cellOf(foe->x)),
                                std::abs(cellOf(u.y) - cellOf(foe->y)));
                            inWeaponRange = (d <= range);
                        }
                    }
                    ++u.stuckTicks;
                    // Не висим в Move бесконечно, если слот так и не
                    // освободился. Если цель уже в радиусе, фиксируемся
                    // сразу: бой важнее ожидания чужой клетки.
                    if (!inWeaponRange && u.stuckTicks <= 15) continue;
                    u.stuckTicks = 0;
                    u.targetX = -1;
                    u.targetY = -1;
                    u.path.clear();
                    u.pathIndex = 0;
                    u.action = UnitAction::Idle;
                    u.formationHold = true;
                    if (state.grid.free(cellOf(u.x), cellOf(u.y)))
                        snapToCellCenter(u);
                    continue;
                }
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
                    reissueMove(state, u, bestX, bestY, false, true);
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
                                   squadMoveSpeed(state, content, u, false),
                                   squadMoveSpeed(state, content, u, true), state);
                        if (u.x != tx || u.y != ty) continue;
                    }
                } else if (std::abs(cx - u.targetX) <= 1 &&
                           std::abs(cy - u.targetY) <= 1 &&
                            !blockingUnitAt(
                                state, u.targetX, u.targetY, u.owner, u.id,
                                u.groupMove,
                                u.groupMove ? u.squadId : -1, &u, &content)) {
                    // Соседняя клетка при пустом path — шагаем по скорости.
                    moveToward(u, u.targetX, u.targetY,
                               squadMoveSpeed(state, content, u, false),
                               squadMoveSpeed(state, content, u, true), state);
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
            const bool wasGroup = u.groupMove;
            const int squad = u.squadId;
            u.action = UnitAction::Idle;
            if (wasGroup && squad >= 0) {
                u.groupMove = true;
                u.formationHold = true;
            } else {
                u.groupMove = false;
                u.squadId = -1;
                u.formationHold = false;
            }
            const int waypointTarget = u.formationTargetId;
            while (!u.waypoints.empty()) {
                const auto nextWp = u.waypoints.front();
                u.waypoints.erase(u.waypoints.begin());
                if (moveOrderInternal(state, u.id, nextWp.first,
                                      nextWp.second, false, false)) {
                    if (UnitState* now = state.findUnit(u.id)) {
                        now->groupMove = wasGroup;
                        now->squadId = squad;
                        now->formationHold = false;
                        now->formationAnchorX = u.formationAnchorX;
                        now->formationAnchorY = u.formationAnchorY;
                        now->formationSlotX = u.formationSlotX;
                        now->formationSlotY = u.formationSlotY;
                        now->formationTargetId = waypointTarget;
                    }
                    break;
                }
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
        // Formation-колонна обычно не обгоняет идущих впереди. Если же
        // отряд долго стоит в циклической пробке, разрешаем пройти сквозь
        // идущего союзника, чтобы развязать перестроение.
        const bool formationBlocksMoving = u.groupMove && u.stuckTicks < 12;
        if (enteringNewCell &&
            blockingUnitAt(state, nx, ny, u.owner, u.id,
                           formationBlocksMoving,
                           u.groupMove ? u.squadId : -1, &u, &content)) {
            const bool blockedByEnemy =
                enemyInCell(state, nx, ny, u.owner, u.id);
            if (u.groupMove && blockedByEnemy) {
                // «Идти» без реакции: враг не фиксирует строй и не начинает
                // бой. Ищем обход без ограничения по длине; если пути нет —
                // ждём, но не атакуем.
                if (u.stance == UnitStance::MoveOnly) {
                    ++u.stuckTicks;
                    if (u.timer <= 0 && u.stuckTicks >= 2 &&
                        u.targetX >= 0 && u.targetY >= 0) {
                        const int tx = u.targetX;
                        const int ty = u.targetY;
                        if (!reissueMove(state, u, tx, ty, false, false))
                            u.timer = 15;
                        else
                            u.stuckTicks = 0;
                    }
                    continue;
                }
                if (!u.formationHold) freezeSquadInternal(state, u);
                u.stuckTicks = 0;
                continue;
            }
            if (u.groupMove && !blockedByEnemy) {
                // Если впереди идущий (не застрявший) союзник, formation
                // просто следует за ним; не считаем это затором и не
                // останавливаем колонну через 60 тиков.
                bool movingBlocker = false;
                for (int idx = state.firstUnitAtCell(nx, ny); idx >= 0;
                     idx = state.nextUnitInCell(idx)) {
                    const UnitState& b = state.units[std::size_t(idx)];
                    if (!b.alive || b.inside || b.id == u.id) continue;
                    if (b.owner == u.owner && b.action == UnitAction::Move &&
                        b.movedThisTick) {
                        movingBlocker = true;
                        break;
                    }
                }
                if (movingBlocker) {
                    u.stuckTicks = 0;
                    continue;
                }
            }
            ++u.stuckTicks;
            // Групповой приказ: временный затор своими — не повод искать
            // обход вокруг стены. Ждём/уплотняемся; обход остаётся только
            // если цель недостижима по самой карте (статической сетке).
            if (u.groupMove && !blockedByEnemy) {
                if (u.stuckTicks > 6 && u.timer <= 0) {
                    if (staticPathExistsTo(state, u)) {
                        u.timer = 15;
                    } else {
                        // Цель действительно отрезана картой: возвращаем
                        // обычный fallback (ближайшая достижимая клетка).
                        u.groupMove = false;
                        u.squadId = -1;
                        u.formationHold = false;
                    }
                }
                if (u.groupMove) continue;
            }
            // Боец упёрся в союзника — сразу отдаём выбор слота бою.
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
                u.groupMove = false;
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
                    if (reissueMove(state, u, u.targetX, u.targetY, keep,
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
                        u.groupMove = false;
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
        moveToward(u, nx, ny, squadMoveSpeed(state, content, u, false),
                   squadMoveSpeed(state, content, u, true), state);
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
                if (reissueMove(state, u, u.targetX, u.targetY, keep, false)) {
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
                u.groupMove = false;
                u.stuckTicks = 0;
            }
        } else {
            u.stuckTicks = 0;
        }
    }
}

}  // namespace br
