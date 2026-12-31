// core/sim_economy — добыча ресурсов и доставка: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/resources.h, core/map.h.
#include "core/sim_internal.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/fog.h"
#include "core/building_access.h"

namespace br {

// ---- Добыча ресурсов (экономика) ----

// Лесная клетка? Описание — в sim.h.
bool isForestTile(const Content& content, const MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return false;
    const int v = map.tile(std::uint16_t(x), std::uint16_t(y));
    // Роли из tiles_semantics.json; пусто — прежние тайлы 61..63.
    if (content.tileRoles.forest.empty())
        return (v >= 61 && v <= 63) || v == 384;
    for (int t : content.tileRoles.forest)
        if (t == v) return true;
    return false;
}

// Центр шахты? Описание — в sim.h.
bool isMineTile(const Content& content, const MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return false;
    const int v = map.tile(std::uint16_t(x), std::uint16_t(y));
    // Роли из tiles_semantics.json; пусто — прежний тайл 78.
    if (content.tileRoles.mineCenter.empty()) return v == 78;
    for (int t : content.tileRoles.mineCenter)
        if (t == v) return true;
    return false;
}

namespace {

// Рабочий с грузом, которому некуда его нести, должен стоять. Оставлять
// UnitAction::Harvest нельзя: рендер использует для Harvest шаговые кадры,
// и спрайт начинает «маршировать» на месте. Фазу 2 и harvestX/Y сохраняем:
// когда склад появится, рабочий сам продолжит доставку.
void waitWithCargoForDropoff(UnitState& u) {
    u.harvestPhase = 2;
    u.harvestTimer = 0;
    u.action = UnitAction::Idle;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.path.clear();
    u.pathIndex = 0;
    u.targetX = -1;
    u.targetY = -1;
    u.timer = 0;
}

// Ищет ближайшую подходящую клетку карты в радиусе.
//
// logic: перебор по расширяющимся квадратам, возвращается первая
// подходящая — этого достаточно для добычи.
//
// Вход: map; fromX/fromY — откуда искать; radius; mine — искать шахту
//   или лес; outX/outY — куда записать результат.
// Выход: true, если клетка найдена.
// Есть ли рядом с клеткой свободная клетка для подхода.
bool hasFreeApproach(const SimState& state, int x, int y,
                     int ignoreUnitId = -1) {
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int ax = x + dx;
            const int ay = y + dy;
            if (!state.grid.free(ax, ay)) continue;
            bool occupied = false;
            for (int idx = state.firstUnitAtCell(ax, ay); idx >= 0;
                 idx = state.nextUnitInCell(idx)) {
                const UnitState& other = state.units[std::size_t(idx)];
                if (!other.alive || other.inside ||
                    other.id == ignoreUnitId)
                    continue;
                if (other.action != UnitAction::Move) {
                    occupied = true;
                    break;
                }
            }
            // Учитываем идущих к этой же клетке: иначе несколько лесорубов
            // нацеливаются на одно дерево с одним проходом и застревают
            // в очереди, перестраивая маршрут по кругу.
            if (!occupied) {
                for (const UnitState& other : state.units) {
                    if (!other.alive || other.inside ||
                        other.id == ignoreUnitId)
                        continue;
                    if (other.action == UnitAction::Move &&
                        other.targetX >= 0 && other.targetY >= 0 &&
                        other.targetX == ax && other.targetY == ay) {
                        occupied = true;
                        break;
                    }
                }
            }
            if (!occupied) return true;
        }
    }
    return false;
}

bool isSkipped(const std::vector<int>* skip, int packed) {
    if (!skip) return false;
    for (int v : *skip)
        if (v == packed) return true;
    return false;
}

bool findNearestSource(const Content& content, const SimState& state,
                       int fromX, int fromY, int radius, bool mine,
                       int* outX, int* outY,
                       const std::vector<int>* skip = nullptr,
                       const FogState* fog = nullptr,
                       int ignoreUnitId = -1) {
    for (int r = 0; r <= radius; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                // Только рамка радиуса, иначе клетки перебираются дважды.
                if (r > 0 && std::abs(dx) != r && std::abs(dy) != r) continue;
                const int x = fromX + dx;
                const int y = fromY + dy;
                if (fog && !fogSeen(*fog, x, y)) continue;
                const bool hit = mine ? isMineTile(content, content.map, x, y)
                                      : isForestTile(content, content.map, x, y);
                if (!hit) continue;
                if (!hasFreeApproach(state, x, y, ignoreUnitId)) continue;
                if (isSkipped(skip, state.grid.pack(x, y))) continue;
                *outX = x;
                *outY = y;
                return true;
            }
        }
    }
    return false;
}

// Подбирает достижимое дерево и сразу строит к нему маршрут.
// Сначала ищет дерево, не занятое другими лесорубами; если таких в округе нет,
// разрешает делить уже занятое дерево.
// Задержка перед повторной попыткой найти клетку сброса задаётся в
// sim_internal.h (kAccessRetryTicks, backoff до kAccessRetryMax).

// Отводит рабочего с грузом от входа в шахту (кольцо 3..5 от центра),
// если путь к складу сейчас заблокирован, чтобы не запирать других рабочих.
bool stepAsideFromMineEntrance(SimState& state, UnitState& u, int mx, int my) {
    if (!u.harvestMine) return false;
    if (mx < 0 || my < 0 || !nearCell(u, mx, my, 2)) return false;
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    int bestX = -1;
    int bestY = -1;
    int bestDist = 1 << 30;
    for (int r = 3; r <= 5 && bestX < 0; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                const int nx = mx + dx;
                const int ny = my + dy;
                if (!state.grid.free(nx, ny)) continue;
                bool busy = false;
                for (int idx = state.firstUnitAtCell(nx, ny); idx >= 0;
                     idx = state.nextUnitInCell(idx)) {
                    const UnitState& o = state.units[std::size_t(idx)];
                    if (o.alive && !o.inside && o.id != u.id) {
                        busy = true;
                        break;
                    }
                }
                if (busy) continue;
                const int d = std::abs(nx - ux) + std::abs(ny - uy);
                if (d < bestDist) {
                    bestDist = d;
                    bestX = nx;
                    bestY = ny;
                }
            }
        }
    }
    if (bestX < 0) return false;
    return moveOrderInternal(state, u.id, bestX, bestY, true);
}

// Подбирает свободную незанятую клетку по периметру склада.
//
// preferX/preferY — уже выбранная цель рабочего (-1,-1 = нет).
// Если она всё ещё на периметре, свободна и до неё есть путь, возвращает её
// без перевыбора: это защита от осцилляции между двумя равноудалёнными
// клетками, когда рабочий и его сосед попеременно перехватывают одну точку.
//
// Возврат false означает «на периметре нет свободных клеток». Вызывающий
// должен НЕ отправлять рабочего в (bx, by) в обход, а подождать:
// Idle + timer = kAccessRetryTicks.
bool pickDropoffCell(SimState& state, int bx, int by, int bsize,
                     int ux, int uy, int ignoreUnitId,
                     int preferX, int preferY,
                     int& outX, int& outY) {
    (void)ux;
    (void)uy;
    BuildingState b;
    b.alive = true;
    b.cx = bx;
    b.cy = by;
    b.size = bsize;
    BuildingAccess access;
    if (!findBuildingAccess(state, b, ignoreUnitId, BuildingUse::Dropoff,
                            nullptr, false, 0, preferX, preferY, access))
        return false;
    outX = access.x;
    outY = access.y;
    return true;
}

// Подбирает достижимую свободную клетку входа в рудник (периметр 2).
// Учитывает занятость юнитами и резервы других рабочих, чтобы двое не
// выбирали одну и ту же клетку и не дёргались на месте.
bool pickMineEntranceCell(SimState& state, int mx, int my, int bsize, int ux,
                          int uy, int ignoreId, int& outX, int& outY) {
    (void)ux;
    (void)uy;
    BuildingState b;
    b.alive = true;
    b.cx = mx;
    b.cy = my;
    b.size = bsize;
    BuildingAccess access;
    if (!findBuildingAccess(state, b, ignoreId, BuildingUse::MineEntrance,
                            nullptr, false, 0, -1, -1, access))
        return false;
    outX = access.x;
    outY = access.y;
    return true;
}

bool assignReachableForest(SimState& state, const Content& content,
                           UnitState& u, const FogState* fog = nullptr) {
    std::vector<int> claimed;
    claimed.reserve(state.units.size());
    for (const UnitState& other : state.units) {
        if (!other.alive || other.id == u.id || other.harvestMine) continue;
        if (other.harvestX >= 0 && other.harvestY >= 0)
            claimed.push_back(state.grid.pack(other.harvestX, other.harvestY));
    }

    // Район рубки — точка клика игрока. Не перезаписываем её найденным
    // деревом: иначе после временной занятости ближних деревьев рабочий
    // уходит к лесу у склада и больше не возвращается к клику.
    if (u.harvestOriginX < 0 || u.harvestOriginY < 0) {
        u.harvestOriginX = u.x / kCellUnits;
        u.harvestOriginY = u.y / kCellUnits;
    }
    const int originX = u.harvestOriginX;
    const int originY = u.harvestOriginY;

    // Радиус расширяем постепенно и всегда от клика. Внутри радиуса
    // сначала не трогаем деревья, занятые другими лесорубами, затем
    // разрешаем делить их. Только когда весь район пуст — идём дальше.
    static constexpr int kRadii[] = {8, 16, 48};
    for (int radius : kRadii) {
        const int passes = claimed.empty() ? 1 : 2;
        for (int pass = 0; pass < passes; ++pass) {
            std::vector<int> skipped =
                (pass == 0) ? claimed : std::vector<int>{};
            skipped.reserve(skipped.size() + 32);
            for (int attempt = 0; attempt < 32; ++attempt) {
                int nx = -1;
                int ny = -1;
                if (!findNearestSource(content, state, originX, originY,
                                       radius, false, &nx, &ny, &skipped, fog,
                                       u.id))
                    break;
                u.harvestX = nx;
                u.harvestY = ny;
                if (moveOrderInternal(state, u.id, nx, ny, true)) return true;
                skipped.push_back(state.grid.pack(nx, ny));
            }
        }
    }
    return false;
}

// Клетка здания-приёмника: ближайшее своё здание нужного ключа, иначе любое.
//
// Вход: state; content; side; preferKey — ключ здания ("sawmill"/"main").
// Выход: true и клетка центра здания в outX/outY.
bool findDropBuilding(const SimState& state, const Content& content, int side,
                      const char* preferKey, int fromX, int fromY, int* outX,
                      int* outY, int* outSize,
                      const FogState* fog = nullptr) {
    const BuildingState* best = nullptr;
    const BuildingState* any = nullptr;
    int bestD = 0;
    int anyD = 0;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        if (fog && !fogSeen(*fog, b.cx, b.cy)) continue;
        const int dx = b.cx > fromX ? b.cx - fromX : fromX - b.cx;
        const int dy = b.cy > fromY ? b.cy - fromY : fromY - b.cy;
        const int d = dx > dy ? dx : dy;
        if (!any || d < anyD) {
            any = &b;
            anyD = d;
        }
        const BuildingInfo* info = content.rules.building(b.type);
        if (!info || info->key != preferKey) continue;
        if (!best || d < bestD) {
            best = &b;
            bestD = d;
        }
    }
    const BuildingState* use = best ? best : any;
    if (!use) return false;
    *outX = use->cx;
    *outY = use->cy;
    if (outSize) *outSize = use->size;
    return true;
}

// Есть ли у здания клетка периметра, достижимая по статической карте
// (юниты не учитываются). Нужно, чтобы отличить «проход занят юнитами»
// (рабочий ждёт с backoff) от «подхода физически нет» (пробуем другой
// склад, а не стоим у стены до конца партии).
bool hasStaticAccess(const SimState& state, const BuildingState& b, int sx,
                     int sy) {
    const BuildingFootprint fp = buildingFootprintAt(b.cx, b.cy, b.size);
    for (int y = fp.y0 - 1; y <= fp.y1 + 1; ++y) {
        for (int x = fp.x0 - 1; x <= fp.x1 + 1; ++x) {
            if (buildingFootprintDistance(fp, x, y) != 1) continue;
            if (!state.grid.free(x, y)) continue;
            if (x == sx && y == sy) return true;
            if (!findPath(state.grid, sx, sy, x, y).empty()) return true;
        }
    }
    return false;
}

// Ближайший склад, принимающий ресурс: дерево — main/sawmill,
// золото — main/fort (включая kungi-варианты).
//
// requireAccess — не выбирать склад, к которому нет статического прохода.
// Если таких складов нет вовсе, возвращается ближайший: рабочий останется
// ждать у него (поведение «не обходить затор» сохраняется).
bool findNearestDropoff(const SimState& state, const Content& content, int side,
                        int fromX, int fromY, bool mine, int* outX, int* outY,
                        int* outSize, bool requireAccess = false) {
    int bestDist = 1 << 30;
    const BuildingState* best = nullptr;
    int fallbackDist = 1 << 30;
    const BuildingState* fallback = nullptr;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (!info || !buildingAcceptsResource(*info, mine)) continue;
        const int dx = b.cx > fromX ? b.cx - fromX : fromX - b.cx;
        const int dy = b.cy > fromY ? b.cy - fromY : fromY - b.cy;
        const int dist = dx > dy ? dx : dy;
        if (!fallback || dist < fallbackDist) {
            fallback = &b;
            fallbackDist = dist;
        }
        if (requireAccess && !hasStaticAccess(state, b, fromX, fromY)) continue;
        if (!best || dist < bestDist) {
            best = &b;
            bestDist = dist;
        }
    }
    if (!best) best = fallback;
    if (!best) return false;
    *outX = best->cx;
    *outY = best->cy;
    if (outSize) *outSize = best->size;
    return true;
}

// Делает юнита «с грузом»: меняет вид на вариант из данных.
void putCarryView(UnitState& u, const Content& content, bool money) {
    const UnitSprite* sp = content.catalog.byId(u.type);
    if (std::getenv("BR_HARVEST_TRACE"))
        std::printf("  [вид] юнит %d тип %d money %d carry=%d\n", u.id, u.type,
                    money ? 1 : 0, sp ? (money ? sp->carryMoney : sp->carryWood) : -99);
    if (!sp) return;
    const int carry = money ? sp->carryMoney : sp->carryWood;
    if (carry < 0) return;
    if (u.baseType < 0) u.baseType = u.type;
    u.type = carry;
}

// Возвращает обычный вид рабочего.
void dropCarryView(UnitState& u) {
    if (u.baseType >= 0) {
        u.type = u.baseType;
        u.baseType = -1;
    }
}

// Ищет свободную от препятствий и других юнитов клетку для выхода из шахты.
// Если всё вблизи занято — расширяет поиск до границ карты и разрешает
// встать на клетку с союзником.
void exitMineToFreeCell(const SimState& state, UnitState& u) {
    const int mx = u.harvestX;
    const int my = u.harvestY;
    const int anchorX = (u.mineEnterX >= 0) ? u.mineEnterX : mx;
    const int anchorY = (u.mineEnterY >= 0) ? u.mineEnterY : my;
    const int maxR = std::max(state.grid.width, state.grid.height);

    // 1. В первую очередь выходим ровно в клетку, откуда зашли.
    // Свои юниты пропускают идущего рабочего с грузом.
    if (u.mineEnterX >= 0 && u.mineEnterY >= 0 &&
        state.grid.free(anchorX, anchorY)) {
        bool blockedByEnemy = false;
        for (const UnitState& other : state.units) {
            if (!other.alive || other.inside || other.id == u.id) continue;
            if (other.owner != u.owner &&
                other.x / kCellUnits == anchorX &&
                other.y / kCellUnits == anchorY) {
                blockedByEnemy = true;
                break;
            }
        }
        if (!blockedByEnemy) {
            u.x = cellCenter(anchorX);
            u.y = cellCenter(anchorY);
            u.mineEnterX = -1;
            u.mineEnterY = -1;
            u.inside = false;
            return;
        }
    }

    auto cellOccupied = [&](int x, int y, int exitPass) {
        for (const UnitState& other : state.units) {
            if (!other.alive || other.inside || other.id == u.id) continue;
            if (other.x / kCellUnits != x || other.y / kCellUnits != y)
                continue;
            // Первый проход ищет полностью свободную клетку. Во втором
            // разрешаем встать к союзнику, но не на врага.
            if (exitPass == 0) return true;
            if (other.owner != u.owner) return true;
        }
        return false;
    };

    // Проход 0: свободная клетка без юнитов.
    // Проход 1: любая проходимая клетка (если вход забит войсками).
    // Из подходящих клеток выбираем ближайшую к точке входа.
    for (int pass = 0; pass < 2; ++pass) {
        int bestX = -1;
        int bestY = -1;
        int bestDist = 1 << 30;
        for (int r = 1; r <= maxR; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int x = mx + dx;
                    const int y = my + dy;
                    if (!state.grid.free(x, y)) continue;
                    if (cellOccupied(x, y, pass)) continue;
                    const int dist = std::abs(x - anchorX) + std::abs(y - anchorY);
                    if (dist < bestDist) {
                        bestDist = dist;
                        bestX = x;
                        bestY = y;
                    }
                }
            }
            if (bestX >= 0) break;
        }
        if (bestX >= 0) {
            u.x = cellCenter(bestX);
            u.y = cellCenter(bestY);
            u.mineEnterX = -1;
            u.mineEnterY = -1;
            u.inside = false;
            return;
        }
    }
    u.mineEnterX = -1;
    u.mineEnterY = -1;
    u.inside = false;
}

// Сколько рабочих сейчас находится внутри шахты с центром (mx, my).
int countWorkersInsideMine(const SimState& state, int mx, int my) {
    int count = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive || !u.inside || !u.harvestMine) continue;
        if (u.harvestX == mx && u.harvestY == my) ++count;
    }
    return count;
}

}  // namespace

bool hasKnownHarvestSource(const SimState& state, const Content& content,
                           bool mine, const FogState* fog) {
    if (mine) {
        for (const BuildingState& b : state.buildings) {
            if (!b.alive || b.owner != 2) continue;
            const BuildingInfo* info = content.rules.building(b.type);
            if (!info || info->key != "mine") continue;
            if (!fog || fogSeen(*fog, b.cx, b.cy)) return true;
        }
    }
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (fog && !fogSeen(*fog, x, y)) continue;
            const bool hit = mine ? isMineTile(content, content.map, x, y)
                                  : isForestTile(content, content.map, x, y);
            if (hit) return true;
        }
    }
    return false;
}

// Приказ рабочему добывать ресурс. Описание — в sim.h.
bool orderHarvest(SimState& state, const Content& content, int unitId, bool mine,
                  const FogState* fog, bool manual) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;

    const UnitSprite* sp = content.catalog.byId(u->type);
    if (!sp || sp->role != "worker") return false;

    const int sx = u->x / kCellUnits;
    const int sy = u->y / kCellUnits;

    int tx = -1;
    int ty = -1;
    if (mine) {
        // Шахта — здание, ищем среди зданий; если их нет, пробуем клетки.
        if (!findDropBuilding(state, content, 2, "mine", sx, sy, &tx, &ty,
                              nullptr, fog)) {
            if (!findNearestSource(content, state, sx, sy, 48, true, &tx,
                                   &ty, nullptr, fog, u->id))
                return false;
        }
    } else if (!findNearestSource(content, state, sx, sy, 48, false,
                                  &tx, &ty, nullptr, fog, u->id)) {
        return false;
    }
    u->harvestManual = manual;

    if (u->carryAmount > 0 || u->carryKind >= 0 ||
        u->baseType >= 0 || u->type == 1 || u->type == 2 || u->type == 10 ||
        u->type == 11) {
        if (orderDeliverCargo(state, content, unitId)) {
            u->harvestX = tx;
            u->harvestY = ty;
            u->harvestOriginX = mine ? -1 : tx;
            u->harvestOriginY = mine ? -1 : ty;
            u->harvestMine = mine;
            return true;
        }
    }

    u->harvestPhase = 0;
    u->harvestX = tx;
    u->harvestY = ty;
    u->harvestOriginX = mine ? -1 : tx;
    u->harvestOriginY = mine ? -1 : ty;
    u->harvestMine = mine;
    u->harvestTimer = 0;
    u->carryKind = -1;
    u->carryAmount = 0;
    u->queuedMove = false;
    u->targetId = -1;

    if (!mine && !assignReachableForest(state, content, *u, fog)) {
        u->harvestX = -1;
        u->harvestY = -1;
        u->harvestOriginX = -1;
        u->harvestOriginY = -1;
        return false;
    }
    if (mine) {
        int bsize = 3;
        for (const BuildingState& b : state.buildings)
            if (b.alive && b.cx == tx && b.cy == ty) {
                bsize = b.size;
                break;
            }
        int ex = -1;
        int ey = -1;
        if (pickMineEntranceCell(state, tx, ty, bsize, sx, sy, u->id, ex,
                                 ey) &&
            moveOrderInternal(state, unitId, ex, ey, true)) {
            return true;
        }
        enterAccessWait(*u, state.peasantWaitTicks);
        return true;
    }
    return true;
}

// Приказ добывать конкретную клетку (лес или шахту).
//
// Логика: проверяем, что в клетке действительно лес (61..63) или центр
// шахты (78), и ставим рабочий цикл на эту клетку — без поиска ближайшего
// источника. Так работает клик правой кнопкой по лесу или шахте.
//
// Вход: state; content; unitId; cellX/cellY — куда кликнули; mine — если
//   true, ожидается шахта, иначе лес.
// Выход: true, если приказ принят.
bool orderHarvestAt(SimState& state, const Content& content, int unitId,
                    int cellX, int cellY, bool mine,
                    const FogState* fog, bool manual) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;

    const UnitSprite* sp = content.catalog.byId(u->type);
    if (!sp || sp->role != "worker") return false;

    int tx = cellX;
    int ty = cellY;
    bool ok = false;
    if (mine) {
        // Клик мог прийти по кайме рудника: приводим к клетке центра.
        int bx = cellX;
        int by = cellY;
        if (!buildingCenterAt(content.map, cellX, cellY, &bx, &by) ||
            !isMineTile(content, content.map, bx, by))
            return false;
        tx = bx;
        ty = by;
        ok = true;
    } else {
        // Для леса решает клетка клика: дерево должно быть разведано.
        if (fog && !fogSeen(*fog, cellX, cellY)) return false;
        ok = isForestTile(content, content.map, cellX, cellY);
        if (ok && !hasFreeApproach(state, cellX, cellY, u->id)) {
            // Клик в глубь чащи: рубим доступную кромку рядом.
            if (!findNearestSource(content, state, cellX, cellY, 6, false,
                                   &tx, &ty, nullptr, fog, u->id))
                return false;
        }
    }
    if (!ok) return false;
    u->harvestManual = manual;

    // Видимость рудника проверяем по всему блоку, а не по клетке клика:
    // подсказка под курсором (game/session.cpp) считает так же, поэтому
    // «рамка видна» и «приказ принят» принимают одинаковое решение. Раньше
    // клик по ещё не разведанной кайме отклонялся, рабочий просто шёл к
    // краю рудника, и нужен был второй клик.
    if (mine && fog) {
        int size = 3;
        for (const BuildingState& b : state.buildings)
            if (b.alive && b.cx == tx && b.cy == ty) {
                size = b.size;
                break;
            }
        const int lo = -1;
        const int hi = (size >= 3) ? 1 : 0;
        bool anySeen = false;
        for (int dy = lo; dy <= hi && !anySeen; ++dy)
            for (int dx = lo; dx <= hi; ++dx)
                if (fogSeen(*fog, tx + dx, ty + dy)) {
                    anySeen = true;
                    break;
                }
        if (!anySeen) return false;
    }

    if (u->carryAmount > 0 || u->carryKind >= 0 ||
        u->baseType >= 0 || u->type == 1 || u->type == 2 || u->type == 10 ||
        u->type == 11) {
        if (orderDeliverCargo(state, content, unitId)) {
            u->harvestX = tx;
            u->harvestY = ty;
            u->harvestOriginX = cellX;
            u->harvestOriginY = cellY;
            u->harvestMine = mine;
            return true;
        }
    }

    u->harvestPhase = 0;
    u->harvestX = tx;
    u->harvestY = ty;
    u->harvestOriginX = cellX;
    u->harvestOriginY = cellY;
    u->harvestMine = mine;
    u->harvestTimer = 0;
    u->carryKind = -1;
    u->carryAmount = 0;
    u->queuedMove = false;
    u->targetId = -1;

    if (mine) {
        int bsize = 3;
        for (const BuildingState& b : state.buildings)
            if (b.alive && b.cx == tx && b.cy == ty) {
                bsize = b.size;
                break;
            }
        int ex = -1;
        int ey = -1;
        if (pickMineEntranceCell(state, tx, ty, bsize, u->x / kCellUnits,
                                 u->y / kCellUnits, u->id, ex, ey) &&
            moveOrderInternal(state, unitId, ex, ey, true)) {
            return true;
        }
        enterAccessWait(*u, state.peasantWaitTicks);
        return true;
    }
    if (!moveOrderInternal(state, unitId, tx, ty, true)) {
        if (!assignReachableForest(state, content, *u, fog)) {
            u->harvestX = -1;
            u->harvestY = -1;
            u->harvestOriginX = -1;
            u->harvestOriginY = -1;
            u->harvestManual = false;
            return false;
        }
    }
    return true;
}

// Прекращает добычу и возвращает обычный вид.
// Групповой приказ рубить лес в районе (cellX, cellY).
int orderGroupHarvestAt(SimState& state, const Content& content,
                        const std::vector<int>& ids, int cellX, int cellY,
                        const FogState* fog) {
    if (ids.empty()) return 0;

    std::vector<int> claimed;
    claimed.reserve(state.units.size() + ids.size());
    for (const UnitState& u : state.units) {
        if (!u.alive || u.harvestMine || u.harvestX < 0) continue;
        bool inGroup = false;
        for (int id : ids)
            if (id == u.id) inGroup = true;
        if (!inGroup)
            claimed.push_back(state.grid.pack(u.harvestX, u.harvestY));
    }

    int started = 0;
    for (int id : ids) {
        UnitState* u = state.findUnit(id);
        if (!u || !u->alive) continue;
        const UnitSprite* sp = content.catalog.byId(u->type);
        if (!sp || sp->role != "worker") continue;
        u->harvestManual = true;

        if (u->carryAmount > 0 || u->carryKind >= 0 ||
            u->baseType >= 0 || u->type == 1 || u->type == 2 ||
            u->type == 10 || u->type == 11) {
            int tx = cellX;
            int ty = cellY;
            if (!isForestTile(content, content.map, tx, ty) ||
                !hasFreeApproach(state, tx, ty, u->id)) {
                findNearestSource(content, state, cellX, cellY, 6, false, &tx,
                                  &ty, &claimed, fog, id);
            }
            if (orderDeliverCargo(state, content, id)) {
                u->harvestX = tx;
                u->harvestY = ty;
                u->harvestOriginX = cellX;
                u->harvestOriginY = cellY;
                u->harvestMine = false;
                if (tx >= 0 && ty >= 0)
                    claimed.push_back(state.grid.pack(tx, ty));
                ++started;
                continue;
            }
        }

        u->harvestPhase = 0;
        u->harvestOriginX = cellX;
        u->harvestOriginY = cellY;
        u->harvestMine = false;
        u->harvestTimer = 0;
        u->carryKind = -1;
        u->carryAmount = 0;
        u->targetId = -1;

        bool assigned = false;
        for (int pass = 0; pass < 2 && !assigned; ++pass) {
            std::vector<int> skipped =
                (pass == 0) ? claimed : std::vector<int>{};
            for (int attempt = 0; attempt < 12; ++attempt) {
                int tx = -1;
                int ty = -1;
                if (!findNearestSource(content, state, cellX, cellY, 6,
                                       false, &tx, &ty, &skipped, fog, id))
                    break;
                u->harvestX = tx;
                u->harvestY = ty;
                if (moveOrderInternal(state, id, tx, ty, true)) {
                    assigned = true;
                    break;
                }
                skipped.push_back(state.grid.pack(tx, ty));
            }
            if (claimed.empty()) break;
        }
        if (!assigned && !assignReachableForest(state, content, *u, fog)) {
            u->harvestX = -1;
            u->harvestY = -1;
            u->harvestOriginX = -1;
            u->harvestOriginY = -1;
            u->harvestManual = false;
            continue;
        }
        claimed.push_back(state.grid.pack(u->harvestX, u->harvestY));
        ++started;
    }
    return started;
}

// Групповой приказ добывать: для леса сначала находим район у первого рабочего.
int orderGroupHarvest(SimState& state, const Content& content,
                      const std::vector<int>& ids, bool mine,
                      const FogState* fog) {
    if (ids.empty()) return 0;
    if (mine) {
        // Правильное поведение: вся группа идёт на один ближайший рудник,
        // а не разбегается по разным концам карты к дальним шахтам.
        // Лишние рабочие ждут очереди у входа (вместимость рудника — 2).
        int started = 0;
        for (int id : ids)
            if (orderHarvest(state, content, id, true, fog, true)) ++started;
        return started;
    }

    for (int id : ids) {
        const UnitState* first = state.findUnit(id);
        if (!first || !first->alive) continue;
        const UnitSprite* sp = content.catalog.byId(first->type);
        if (!sp || sp->role != "worker") continue;

        int tx = -1;
        int ty = -1;
        if (!findNearestSource(content, state, first->x / kCellUnits,
                               first->y / kCellUnits, 48, false, &tx, &ty,
                               nullptr, fog, first->id))
            return 0;
        return orderGroupHarvestAt(state, content, ids, tx, ty, fog);
    }
    return 0;
}

void stopHarvestLoop(SimState& state, int unitId) {
    UnitState* u = state.findUnit(unitId);
    if (!u) return;
    // Замах от рубки не должен оставаться: иначе юнит идёт с
    // «вытянутой рукой» (кадр удара).
    u->attackPhase = 0;
    u->attackTicksLeft = 0;
    // Если рабочий был внутри шахты, его надо вывести наружу: иначе он
    // останется невидимым и будет «ходить» из клетки рудника.
    if (u->inside) exitMineToFreeCell(state, *u);
    u->harvestPhase = 0;
    u->harvestTimer = 0;
    u->harvestX = -1;
    u->harvestY = -1;
    u->harvestOriginX = -1;
    u->harvestOriginY = -1;
    u->harvestManual = false;
    u->mineEnterX = -1;
    u->mineEnterY = -1;
    if (u->action == UnitAction::Harvest) u->action = UnitAction::Idle;
}

void dropCargo(SimState& state, int unitId) {
    UnitState* u = state.findUnit(unitId);
    if (!u) return;
    stopHarvestLoop(state, unitId);
    dropCarryView(*u);
    u->carryKind = -1;
    u->carryAmount = 0;
    u->cargoMineX = -1;
    u->cargoMineY = -1;
}

void cancelHarvest(SimState& state, int unitId) {
    dropCargo(state, unitId);
}

bool orderDeliverCargo(SimState& state, const Content& content, int unitId) {
    UnitState* u = state.findUnit(unitId);
    if (!u || !u->alive) return false;

    const bool hasCargo = (u->carryKind >= 0 && u->carryAmount > 0) ||
                          u->type == 1 || u->type == 2 ||
                          u->type == 10 || u->type == 11;
    if (!hasCargo) return false;
    u->queuedMove = false;

    const bool isGold = (u->carryKind == content.resources.moneyIndex &&
                         content.resources.moneyIndex >= 0) ||
                        u->type == 2 || u->type == 11;
    if (isGold) {
        // Старые сейвы и сдача после паники: вернуть запомненный рудник
        // в harvestX/Y, чтобы фаза 2 после сдачи отвела рабочего туда же.
        if (u->harvestX >= 0 && u->harvestY >= 0 &&
            isMineTile(content, content.map, u->harvestX, u->harvestY)) {
            u->cargoMineX = u->harvestX;
            u->cargoMineY = u->harvestY;
        } else if (u->cargoMineX >= 0 && u->cargoMineY >= 0) {
            u->harvestX = u->cargoMineX;
            u->harvestY = u->cargoMineY;
        } else {
            // Старый сейв без запомненного рудника (например, save_slot4):
            // ручной приказ «отнести золото» подбирает ближайший достижимый
            // действующий рудник, чтобы не оставлять рабочего навсегда Idle.
            int bestId = -1;
            int bestPath = 1 << 30;
            const int maxPath = state.grid.width * state.grid.height;
            for (const BuildingState& b : state.buildings) {
                if (!b.alive || b.owner != 2 || b.stock <= 0) continue;
                const BuildingInfo* info = content.rules.building(b.type);
                if (!info || info->key != "mine") continue;
                BuildingAccess access;
                if (!findBuildingAccess(state, b, u->id,
                                        BuildingUse::MineEntrance, nullptr, true,
                                        maxPath, -1, -1, access))
                    continue;
                if (access.pathLen < bestPath) {
                    bestPath = access.pathLen;
                    bestId = b.id;
                }
            }
            if (bestId >= 0) {
                for (const BuildingState& b : state.buildings)
                    if (b.id == bestId) {
                        u->cargoMineX = b.cx;
                        u->cargoMineY = b.cy;
                        u->harvestX = b.cx;
                        u->harvestY = b.cy;
                        break;
                    }
            }
        }
    }
    if (u->carryKind < 0)
        u->carryKind = isGold ? content.resources.moneyIndex
                              : content.resources.woodIndex;
    if (u->carryAmount <= 0)
        u->carryAmount = isGold ? content.resources.moneyPerTrip
                                : content.resources.woodPerTrip;
    u->harvestMine = isGold;
    u->harvestPhase = 2;
    u->harvestTimer = 0;

    int bx = -1;
    int by = -1;
    int bsize = 3;
    if (!findNearestDropoff(state, content, u->owner, u->x / kCellUnits,
                            u->y / kCellUnits, isGold, &bx, &by, &bsize,
                            /*requireAccess=*/true)) {
        waitWithCargoForDropoff(*u);
        return true;
    }
    BuildingState b;
    b.alive = true;
    b.cx = bx;
    b.cy = by;
    b.size = bsize;
    BuildingAccess access;
    if (findBuildingAccess(state, b, unitId, BuildingUse::Dropoff, nullptr,
                           false, 0, -1, -1, access))
        moveOrderInternal(state, unitId, access.x, access.y, true);
    else
        enterAccessWait(*u, state.peasantWaitTicks);
    return true;
}

// Один шаг добычи. Описание состояний — в sim.h (поля harvest*).
void updateHarvest(SimState& state, const Content& content,
                   const FogState* playerFog) {
    const ResourceData& rd = content.resources;
    const bool trace = std::getenv("BR_HARVEST_TRACE") != nullptr;

    for (UnitState& u : state.units) {
        // Приказ активен, пока задан источник; действие при ходьбе — Move,
        // поэтому ориентируемся на harvestX, а не на action.
        const bool delivering = (u.harvestPhase == 2 && u.carryKind >= 0);
        if (!u.alive || (u.harvestX < 0 && !delivering)) continue;
        const FogState* unitFog =
            (u.owner == state.playerSide) ? playerFog : nullptr;

        // Фаза 0: дойти до источника.
        if (u.harvestPhase == 0) {
            // Дерево могло быть срублено другим рабочим или маршрут оборвался —
            // ищем следующее дерево в исходном районе.
            if (!u.harvestMine &&
                (!isForestTile(content, content.map, u.harvestX, u.harvestY) ||
                 (u.action != UnitAction::Move &&
                  !nearCell(u, u.harvestX, u.harvestY, 1)))) {
                if (!assignReachableForest(state, content, u, unitFog)) {
                    u.harvestX = -1;
                    u.harvestY = -1;
                    u.harvestOriginX = -1;
                    u.harvestOriginY = -1;
                    u.harvestManual = false;
                    u.harvestPhase = 0;
                    u.action = UnitAction::Idle;
                    continue;
                }
            }
            const int srcNeed = u.harvestMine ? 2 : 1;
            if (trace && (state.tick % 200) == 0)
                std::printf("[добыча] %d: фаза 0 (%d,%d) -> (%d,%d) действие %d\n",
                            u.id, u.x / kCellUnits, u.y / kCellUnits, u.harvestX,
                            u.harvestY, int(u.action));

            // Ожидание очереди у рудника: если внутри уже двое, останавливаем
            // подходящих рабочих в кольце 3..4, не пуская их к периметру (2).
            if (u.harvestMine && nearCell(u, u.harvestX, u.harvestY, 4)) {
                constexpr int kMaxWorkersPerMine = 2;
                const int insideCount =
                    countWorkersInsideMine(state, u.harvestX, u.harvestY);
                const bool atDoor = nearCell(u, u.harvestX, u.harvestY, 2);
                bool waitAtEntrance = (insideCount >= kMaxWorkersPerMine);

                if (waitAtEntrance && !atDoor) {
                    if (u.action == UnitAction::Move &&
                        alignedToCellCenter(u)) {
                        snapToCellCenter(u);
                        u.path.clear();
                        u.pathIndex = 0;
                        u.targetX = -1;
                        u.targetY = -1;
                        u.action = UnitAction::Idle;
                    }
                    continue;
                }

                // Периметр тоже может быть плотно занят юнитами: тогда входа
                // сейчас нет, и рабочий ждёт, не уходя в обход к краю карты.
                if (!waitAtEntrance) {
                    bool anyFree = false;
                    for (int dy = -2; dy <= 2 && !anyFree; ++dy) {
                        for (int dx = -2; dx <= 2 && !anyFree; ++dx) {
                            if (std::abs(dx) != 2 && std::abs(dy) != 2)
                                continue;
                            const int nx = u.harvestX + dx;
                            const int ny = u.harvestY + dy;
                            if (!state.grid.free(nx, ny)) continue;
                            bool blocked = false;
                            for (int idx = state.firstUnitAtCell(nx, ny);
                                 idx >= 0;
                                 idx = state.nextUnitInCell(idx)) {
                                const UnitState& other =
                                    state.units[std::size_t(idx)];
                                if (!other.alive || other.inside ||
                                    other.id == u.id)
                                    continue;
                                blocked = true;
                                break;
                            }
                            if (!blocked) anyFree = true;
                        }
                    }
                    waitAtEntrance = !anyFree;
                }
                if (waitAtEntrance) {
                    if (u.action == UnitAction::Move) {
                        snapToCellCenter(u);
                        u.path.clear();
                        u.pathIndex = 0;
                        u.targetX = -1;
                        u.targetY = -1;
                        u.action = UnitAction::Idle;
                    }
                    continue;
                }
            }

            if (nearCell(u, u.harvestX, u.harvestY, srcNeed) &&
                alignedToCellCenter(u)) {
                snapToCellCenter(u);
                u.direction = dirBetween(cellCenter(u.harvestX) - u.x,
                                         cellCenter(u.harvestY) - u.y);

                // В руднике одновременно могут работать не более 2 крестьян.
                // Если оба места заняты — рабочий останавливается у входа и ждёт.
                if (u.harvestMine) {
                    constexpr int kMaxWorkersPerMine = 2;
                    if (countWorkersInsideMine(state, u.harvestX, u.harvestY) >=
                        kMaxWorkersPerMine) {
                        if (u.action == UnitAction::Move) {
                            u.path.clear();
                            u.pathIndex = 0;
                            u.targetX = -1;
                            u.targetY = -1;
                            u.action = UnitAction::Idle;
                        }
                        continue;
                    }
                }

                // Шахта могла обрушиться, пока рабочий шёл к ней.
                if (u.harvestMine) {
                    bool mineActive = false;
                    for (const BuildingState& b : state.buildings) {
                        if (b.alive && b.cx == u.harvestX &&
                            b.cy == u.harvestY && b.stock > 0) {
                            mineActive = true;
                            break;
                        }
                    }
                    if (!mineActive) {
                        const int side = u.owner & 1;
                        u.harvestX = -1;
                        u.harvestY = -1;
                        u.harvestPhase = 0;
                        u.harvestTimer = 0;
                        u.path.clear();
                        u.pathIndex = 0;
                        u.action = UnitAction::Idle;
                        int bx = -1;
                        int by = -1;
                        int bsize = 3;
                        if (findNearestDropoff(state, content, side,
                                               u.x / kCellUnits,
                                               u.y / kCellUnits, true,
                                               &bx, &by, &bsize,
                                               /*requireAccess=*/true)) {
                            moveOrderInternal(state, u.id, bx, by, false);
                        }
                        continue;
                    }
                }

                u.harvestPhase = 1;
                const int chopDuration =
                    content.levelFile.underground() ? 48 : rd.chopTicks;
                u.harvestTimer = u.harvestMine ? rd.mineTicks : chopDuration;
                u.action = UnitAction::Harvest;
                u.path.clear();
                // В шахту рабочий заходит внутрь: в оригинале он исчезает с
                // карты (WLiH: ZZ7 -> ZZ57, клетка обнуляется), а через
                // 15 тиков выходит уже с мешком (ZZ23).
                if (u.harvestMine) {
                    u.mineEnterX = u.x / kCellUnits;
                    u.mineEnterY = u.y / kCellUnits;
                    u.x = u.harvestX * kCellUnits + kCellUnits / 2;
                    u.y = u.harvestY * kCellUnits + kCellUnits / 2;
                    u.inside = true;
                }
            } else if (u.action != UnitAction::Move && u.timer <= 0) {
                // Не заказываем путь в центр рудника: fallback мог увести
                // рабочего в обход. Выбираем достижимую клетку периметра.
                if (u.harvestMine) {
                    int bsize = 3;
                    for (const BuildingState& b : state.buildings)
                        if (b.alive && b.cx == u.harvestX &&
                            b.cy == u.harvestY) {
                            bsize = b.size;
                            break;
                        }
                    int ex = -1;
                    int ey = -1;
                    if (pickMineEntranceCell(state, u.harvestX, u.harvestY,
                                             bsize, u.x / kCellUnits,
                                             u.y / kCellUnits, u.id, ex,
                                             ey) &&
                        moveOrderInternal(state, u.id, ex, ey, true)) {
                        continue;
                    }
                    enterAccessWait(u, state.peasantWaitTicks);
                } else if (!moveOrderInternal(state, u.id, u.harvestX,
                                              u.harvestY, true)) {
                    enterAccessWait(u, state.peasantWaitTicks);
                }
            }
            continue;
        }

        // Фаза 1: работа. По окончании берём груз и идём к зданию.
        if (u.harvestPhase == 1) {
            if (!u.harvestMine &&
                !isForestTile(content, content.map, u.harvestX, u.harvestY)) {
                u.attackPhase = 0;
                u.attackTicksLeft = 0;
                u.harvestPhase = 0;
                u.harvestTimer = 0;
                continue;
            }
            if (u.harvestTimer > 0) --u.harvestTimer;
            const int chopDuration =
                content.levelFile.underground() ? 48 : rd.chopTicks;
            // Рубка: замах 4 тика из каждых 10 — видно, что рабочий рубит.
            if (!u.harvestMine) {
                u.direction = dirBetween(cellCenter(u.harvestX) - u.x,
                                         cellCenter(u.harvestY) - u.y);
                const int period = 10;
                const int left = chopDuration - u.harvestTimer;
                u.attackPhase = (left % period) < 4 ? 1 : 0;
            }
            if (u.harvestTimer > 0) continue;

            u.attackPhase = 0;
            u.attackTicksLeft = 0;

            // В подземелье (LEV_T == 1) преграда-дверь ломается, но дерево
            // не добывается: груз не начисляется, возврат на базу не нужен.
            if (!u.harvestMine && content.levelFile.underground()) {
                state.felledTrees.push_back(
                    FelledTree{u.harvestX, u.harvestY});
                u.harvestX = -1;
                u.harvestY = -1;
                u.harvestManual = false;
                u.harvestPhase = 0;
                u.harvestTimer = 0;
                u.inside = false;
                u.action = UnitAction::Idle;
                u.path.clear();
                continue;
            }

            u.carryKind = u.harvestMine ? rd.moneyIndex : rd.woodIndex;
            u.carryAmount = u.harvestMine ? rd.moneyPerTrip : rd.woodPerTrip;

            if (trace)
                std::printf("[добыча] %d взял %d вид %d тип %d, шахта (%d,%d)\n", u.id,
                            u.carryAmount, u.carryKind, u.type, u.harvestX, u.harvestY);
            if (u.harvestMine) {
                // Запас шахты: каждая ходка списывает единицу (datMIN).
                bool mineEmpty = false;
                for (BuildingState& b : state.buildings) {
                    if (b.cx != u.harvestX || b.cy != u.harvestY) continue;
                    if (b.stock <= 0) {
                        u.carryAmount = 0;   // золота нет
                        mineEmpty = true;
                        break;
                    }
                    if (trace)
                        std::printf("  шахта (%d,%d): запас %d -> %d\n", b.cx, b.cy,
                                    b.stock, b.stock - 1);
                    --b.stock;
                    if (b.stock <= 0) {
                        b.alive = false;     // шахта выработана
                        state.led[2] = 100;
                        state.ledX[2] = b.cx;
                        state.ledY[2] = b.cy;
                        state.razedBuildings.push_back(b);
                        spawnBuildingExplosion(state, content, b);
                        state.events.push_back("Рудник истощён!");

                        // Второй рабочий внутри шахты выходит с золотом.
                        for (UnitState& other : state.units) {
                            if (!other.alive || other.id == u.id) continue;
                            if (!other.harvestMine || !other.inside ||
                                other.harvestX != b.cx ||
                                other.harvestY != b.cy)
                                continue;
                            exitMineToFreeCell(state, other);
                            other.carryKind = rd.moneyIndex;
                            other.carryAmount = rd.moneyPerTrip;
                            putCarryView(other, content, true);
                            other.cargoMineX = b.cx;
                            other.cargoMineY = b.cy;
                            other.harvestX = -1;
                            other.harvestY = -1;
                            other.harvestPhase = 2;
                            other.harvestTimer = 0;
                            other.path.clear();
                            other.pathIndex = 0;
                            int bx = -1;
                            int by = -1;
                            int bsize = 3;
                            if (findNearestDropoff(
                                    state, content, other.owner,
                                    other.x / kCellUnits,
                                    other.y / kCellUnits, true, &bx, &by,
                                    &bsize, /*requireAccess=*/true)) {
                                int dropX = -1;
                                int dropY = -1;
                                if (pickDropoffCell(state, bx, by, bsize,
                                                    other.x / kCellUnits,
                                                    other.y / kCellUnits,
                                                    other.id, -1, -1,
                                                    dropX, dropY) &&
                                    moveOrderInternal(state, other.id, dropX,
                                                      dropY, true)) {
                                    other.timer = 0;
                                    break;
                                }
                            }
                            if (stepAsideFromMineEntrance(state, other, b.cx,
                                                          b.cy)) {
                                other.timer = 0;
                                break;
                            }
                            enterAccessWait(other, state.peasantWaitTicks);
                        }
                    }
                    break;
                }
                if (mineEmpty) {
                    // Пустая шахта: рабочий выходит и теряет цель.
                    if (u.inside) exitMineToFreeCell(state, u);
                    u.carryAmount = 0;
                    u.harvestX = -1;
                    u.harvestY = -1;
                    u.harvestPhase = 0;
                    u.harvestTimer = 0;
                    u.action = UnitAction::Idle;
                    u.path.clear();
                    continue;
                }
                // Выходим из шахты на свободную клетку рядом.
                u.cargoMineX = u.harvestX;
                u.cargoMineY = u.harvestY;
                exitMineToFreeCell(state, u);
            }

            // Дерево срублено: игра поставит пень (тайл 6).
            if (!u.harvestMine)
                state.felledTrees.push_back(
                    FelledTree{u.harvestX, u.harvestY});
            putCarryView(u, content, u.harvestMine);

            int bx = -1;
            int by = -1;
            int bsize = 3;
            const bool found = findNearestDropoff(
                state, content, u.owner, u.x / kCellUnits, u.y / kCellUnits,
                u.harvestMine, &bx, &by, &bsize, /*requireAccess=*/true);
            if (!found) {
                // Приёмника нет: переходим в ожидание с грузом, не оставляя
                // действие Harvest (иначе спрайт «марширует» на месте).
                waitWithCargoForDropoff(u);
                continue;
            }
            if (trace)
                std::printf("[добыча] %d взял %d, приёмник (%d,%d) размер %d\n", u.id,
                            u.carryAmount, bx, by, bsize);
            u.harvestPhase = 2;
            int dropX = -1;
            int dropY = -1;
            if (pickDropoffCell(state, bx, by, bsize, u.x / kCellUnits,
                                u.y / kCellUnits, u.id, -1, -1,
                                dropX, dropY) &&
                moveOrderInternal(state, u.id, dropX, dropY, true)) {
                u.timer = 0;
            } else {
                if (stepAsideFromMineEntrance(state, u, u.harvestX,
                                              u.harvestY)) {
                    u.timer = 0;
                    continue;
                }
                enterAccessWait(u, state.peasantWaitTicks);
            }
            continue;
        }

        // Фаза 2: отнести груз и вернуться к источнику.
        if (u.harvestPhase == 2) {
            int bx = -1;
            int by = -1;
            int bsize = 3;
            const bool cargoIsGold =
                (u.carryKind == rd.moneyIndex && rd.moneyIndex >= 0) ||
                u.type == 2 || u.type == 11;
            // Пока рабочий идёт, не считаем A* на каждом тике: ближайший
            // склад нужен только для проверки nearCell. Когда он остановился
            // (Idle/ожидание/сдача), выбираем склад с реальным подходом,
            // чтобы не сдавать груз через стену и не ждать у недостижимого.
            const bool found = findNearestDropoff(
                state, content, u.owner, u.x / kCellUnits, u.y / kCellUnits,
                cargoIsGold, &bx, &by, &bsize,
                /*requireAccess=*/u.action != UnitAction::Move);
            if (!found) {
                // Склада нет (главное/лесопилка уничтожены): стоим с грузом,
                // не изображая бесконечную ходьбу/рубку на месте.
                waitWithCargoForDropoff(u);
                continue;
            }

            if (trace && (state.tick % 200) == 0)
                std::printf("[добыча] %d: фаза 2 (%d,%d) -> (%d,%d) действие %d, путь %zu\n",
                            u.id, u.x / kCellUnits, u.y / kCellUnits, bx, by,
                            int(u.action), u.path.size());
            if (buildingFootprintDistance(bx, by, bsize, u.x / kCellUnits,
                                          u.y / kCellUnits) > 1 ||
                !alignedToCellCenter(u)) {
                if (u.action != UnitAction::Move && u.timer <= 0) {
                    int dropX = -1;
                    int dropY = -1;
                    if (!pickDropoffCell(state, bx, by, bsize,
                                         u.x / kCellUnits,
                                         u.y / kCellUnits, u.id,
                                         u.targetX, u.targetY,
                                         dropX, dropY) ||
                        !moveOrderInternal(state, u.id, dropX, dropY,
                                           true)) {
                        if (stepAsideFromMineEntrance(state, u, u.harvestX,
                                                      u.harvestY)) {
                            u.timer = 0;
                            continue;
                        }
                        enterAccessWait(u, state.peasantWaitTicks);
                    }
                }
                continue;
            }

            snapToCellCenter(u);
            if (trace)
                std::printf("[добыча] %d сдаёт %d у (%d,%d)\n", u.id, u.carryAmount,
                            bx, by);
            if (u.carryKind >= 0 && u.carryAmount > 0) {
                const int side = u.owner & 1;
                int credited = u.carryAmount;
                // Множитель добычи ИИ: 100 — без бонуса, 150 — +50%.
                // Запас шахты уже списан за ходку, поэтому бонус не
                // ускоряет истощение рудника.
                if (u.owner != state.playerSide) {
                    const int pct = state.ai[side].harvestPercent;
                    if (pct != 100)
                        credited = std::max(0, (u.carryAmount * pct + 50) / 100);
                }
                state.pools[std::size_t(side)].add(side, u.carryKind, credited);
            }
            u.carryKind = -1;
            u.carryAmount = 0;
            dropCarryView(u);

            u.harvestPhase = 0;
            // Дерево могло быть срублено, пока рабочий нёс груз.
            if (!u.harvestMine) {
                const bool validTree =
                    (u.harvestX >= 0 && u.harvestY >= 0 &&
                     isForestTile(content, content.map, u.harvestX, u.harvestY));
                if (!validTree ||
                    !moveOrderInternal(state, u.id, u.harvestX, u.harvestY,
                                       true)) {
                    if (!assignReachableForest(state, content, u, unitFog)) {
                        u.harvestX = -1;
                        u.harvestY = -1;
                        u.harvestOriginX = -1;
                        u.harvestOriginY = -1;
                        u.action = UnitAction::Idle;
                        continue;
                    }
                }
            } else {
                // Для золота: если исходная шахта не задана, выработана или
                // недоступна — ищем ближайшую действующую шахту.
                bool validMine = false;
                if (u.harvestX >= 0 && u.harvestY >= 0 &&
                    isMineTile(content, content.map, u.harvestX, u.harvestY)) {
                    for (const BuildingState& b : state.buildings) {
                        if (b.alive && b.cx == u.harvestX && b.cy == u.harvestY &&
                            b.stock > 0) {
                            validMine = true;
                            break;
                        }
                    }
                }
                if (!validMine) {
                    // Новый рудник ищем только рядом и только разведанный:
                    // иначе рабочий уходит в туман/через карту. Путь считаем
                    // не в центр рудника (он непроходим), а до свободной
                    // клетки периметра — см. building_access.
                    // Политика: 0 — выкл, 1 — 20/40, 2 — 40/60, 3 — 60/80.
                    // Настройка игрока не меняет поведение ИИ.
                    const int policy =
                        (u.owner == state.playerSide)
                            ? state.peasantMineSearch
                            : 1;
                    int radius = 20;
                    int maxPath = 40;
                    if (policy <= 0) {
                        radius = 0;
                    } else if (policy == 2) {
                        radius = 40;
                        maxPath = 60;
                    } else if (policy >= 3) {
                        radius = 60;
                        maxPath = 80;
                    }
                    const int ux = u.x / kCellUnits;
                    const int uy = u.y / kCellUnits;
                    int mx = -1;
                    int my = -1;
                    int bestPath = 1 << 30;
                    for (const BuildingState& b : state.buildings) {
                        if (radius <= 0) break;
                        if (!b.alive || b.owner != 2 || b.stock <= 0) continue;
                        const BuildingInfo* info = content.rules.building(b.type);
                        if (!info || info->key != "mine") continue;
                        const int d = std::max(std::abs(b.cx - ux),
                                               std::abs(b.cy - uy));
                        if (d > radius) continue;
                        BuildingAccess access;
                        if (!findBuildingAccess(state, b, u.id,
                                                BuildingUse::MineEntrance,
                                                unitFog, true, maxPath, -1, -1,
                                                access))
                            continue;
                        if (access.pathLen < bestPath) {
                            bestPath = access.pathLen;
                            mx = b.cx;
                            my = b.cy;
                        }
                    }
                    if (mx < 0) {
                        u.harvestX = -1;
                        u.harvestY = -1;
                        u.action = UnitAction::Idle;
                        if (u.owner == state.playerSide) {
                            const std::string msg =
                                "Рудник истощён: рядом нет доступного рудника";
                            bool exists = false;
                            for (const std::string& ev : state.events)
                                if (ev == msg) {
                                    exists = true;
                                    break;
                                }
                            if (!exists) state.events.push_back(msg);
                        }
                        continue;
                    }
                    u.harvestX = mx;
                    u.harvestY = my;
                }
                int bsize = 3;
                for (const BuildingState& b : state.buildings)
                    if (b.alive && b.cx == u.harvestX &&
                        b.cy == u.harvestY) {
                        bsize = b.size;
                        break;
                    }
                int ex = -1;
                int ey = -1;
                if (pickMineEntranceCell(state, u.harvestX, u.harvestY, bsize,
                                         u.x / kCellUnits, u.y / kCellUnits,
                                         u.id, ex, ey) &&
                    moveOrderInternal(state, u.id, ex, ey, true)) {
                    continue;
                }
                enterAccessWait(u, state.peasantWaitTicks);
            }
        }
    }
}

// Простой крестьянина игрока: автопочинка и автодобыча леса.
// Ручные приказы не перебиваются: функция смотрит только Idle-юнитов.
void updatePlayerWorkerAuto(SimState& state, const Content& content,
                            const FogState* playerFog) {
    if (state.playerSide < 0 || state.outcome != MissionOutcome::None)
        return;
    const int moneyIdx = content.resources.moneyIndex;
    const int woodIdx = content.resources.woodIndex;
    constexpr int kAutoRepairReserveMoney = 100;
    constexpr int kAutoRepairReserveWood = 50;
    constexpr int kAutoRetryTicks = 60;

    for (UnitState& u : state.units) {
        if (!u.alive || u.inside || u.owner != state.playerSide) continue;
        if (u.action != UnitAction::Idle || u.targetId >= 0 ||
            u.targetBuildingId >= 0 || u.harvestX >= 0 ||
            u.repairBuildingId >= 0 || u.stance != UnitStance::Normal)
            continue;
        const UnitSprite* sp = content.catalog.byId(u.type);
        if (!sp || sp->role != "worker") continue;
        if (isCarryingCargo(u) || u.carryAmount > 0 || u.timer > 0) continue;
        if (((state.tick + u.id) & 7) != 0) continue;

        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;

        // 1. Автопочинка: ближайшее повреждённое готовое здание.
        if (state.peasantAutoRepair) {
            int bestId = -1;
            int bestD = state.peasantRepairRadius + 1;
            for (const BuildingState& b : state.buildings) {
                if (!b.alive || b.owner != state.playerSide ||
                    b.buildProgress > 0)
                    continue;
                const BuildingInfo* info = content.rules.building(b.type);
                if (!info || info->key == "mine" ||
                    b.hp >= info->health)
                    continue;
                const int d = std::max(std::abs(ux - b.cx),
                                       std::abs(uy - b.cy));
                if (d > state.peasantRepairRadius || d >= bestD) continue;
                bool busy = false;
                for (const UnitState& other : state.units)
                    if (other.alive && other.owner == state.playerSide &&
                        other.repairBuildingId == b.id) {
                        busy = true;
                        break;
                    }
                if (busy) continue;
                bestId = b.id;
                bestD = d;
            }
            if (bestId >= 0) {
                const bool enough =
                    moneyIdx < 0 || woodIdx < 0 ||
                    (state.pools[std::size_t(state.playerSide)].amount(
                         state.playerSide, moneyIdx) >=
                         kAutoRepairReserveMoney + 2 &&
                     state.pools[std::size_t(state.playerSide)].amount(
                         state.playerSide, woodIdx) >=
                         kAutoRepairReserveWood + 3);
                if (enough && orderRepair(state, content, u.id, bestId))
                    continue;
                u.timer = kAutoRetryTicks;
                continue;
            }
        }

        // 2. Автодобыча леса, если починка не нашла цель.
        if (state.peasantAutoWood) {
            int tx = -1;
            int ty = -1;
            if (findNearestSource(content, state, ux, uy,
                                  state.peasantWoodRadius, false, &tx, &ty,
                                  nullptr, playerFog, u.id) &&
                orderHarvestAt(state, content, u.id, tx, ty, false,
                               playerFog))
                continue;
            u.timer = kAutoRetryTicks;
        }
    }
}

}  // namespace br
