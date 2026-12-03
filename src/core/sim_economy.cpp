// core/sim_economy — добыча ресурсов и доставка: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
//
// Зависимости: core/sim_internal.h, core/sim.h, core/resources.h, core/map.h.
#include "core/sim_internal.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace br {

// ---- Добыча ресурсов (экономика) ----

// Лесная клетка? Описание — в sim.h.
bool isForestTile(const Content& content, const MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return false;
    const int v = map.tile(std::uint16_t(x), std::uint16_t(y)) & 0x7F;
    // Роли из tiles_semantics.json; пусто — прежние тайлы 61..63.
    if (content.tileRoles.forest.empty()) return v >= 61 && v <= 63;
    for (int t : content.tileRoles.forest)
        if (t == v) return true;
    return false;
}

// Центр шахты? Описание — в sim.h.
bool isMineTile(const Content& content, const MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return false;
    const int v = map.tile(std::uint16_t(x), std::uint16_t(y)) & 0x7F;
    // Роли из tiles_semantics.json; пусто — прежний тайл 78.
    if (content.tileRoles.mineCenter.empty()) return v == 78;
    for (int t : content.tileRoles.mineCenter)
        if (t == v) return true;
    return false;
}

namespace {

// Ищет ближайшую подходящую клетку карты в радиусе.
//
// logic: перебор по расширяющимся квадратам, возвращается первая
// подходящая — этого достаточно для добычи.
//
// Вход: map; fromX/fromY — откуда искать; radius; mine — искать шахту
//   или лес; outX/outY — куда записать результат.
// Выход: true, если клетка найдена.
bool findNearestSource(const Content& content, int fromX, int fromY, int radius,
                       bool mine, int* outX, int* outY) {
    for (int r = 0; r <= radius; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                // Только рамка радиуса, иначе клетки перебираются дважды.
                if (r > 0 && std::abs(dx) != r && std::abs(dy) != r) continue;
                const int x = fromX + dx;
                const int y = fromY + dy;
                const bool hit = mine ? isMineTile(content, content.map, x, y)
                              : isForestTile(content, content.map, x, y);
                if (!hit) continue;
                *outX = x;
                *outY = y;
                return true;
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
                      int* outY, int* outSize) {
    const BuildingState* best = nullptr;
    const BuildingState* any = nullptr;
    int bestD = 0;
    int anyD = 0;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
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

}  // namespace

// Приказ рабочему добывать ресурс. Описание — в sim.h.
bool orderHarvest(SimState& state, const Content& content, int unitId, bool mine) {
    UnitState* u = nullptr;
    for (UnitState& x : state.units)
        if (x.id == unitId) u = &x;
    if (!u || !u->alive) return false;

    const UnitSprite* sp = content.catalog.byId(u->type);
    if (!sp || sp->role != "worker") return false;

    const int sx = u->x / kCellUnits;
    const int sy = u->y / kCellUnits;

    int tx = -1;
    int ty = -1;
    if (mine) {
        // Шахта — здание, ищем среди зданий; если их нет, пробуем клетки.
        if (!findDropBuilding(state, content, 2, "mine", sx, sy, &tx, &ty, nullptr)) {
            if (!findNearestSource(content, sx, sy, 48, true, &tx, &ty))
                return false;
        }
    } else if (!findNearestSource(content, sx, sy, 48, false, &tx, &ty)) {
        return false;
    }

    u->harvestPhase = 0;
    u->harvestX = tx;
    u->harvestY = ty;
    u->harvestMine = mine;
    u->harvestTimer = 0;
    u->carryKind = -1;
    u->carryAmount = 0;
    u->targetId = -1;

    // Идём к источнику: клетка леса/шахты непроходима, orderMove сам
    // подберёт ближайшую достижимую клетку рядом. Действие остаётся
    // Move — иначе система движения не будет вести юнита.
    moveOrderInternal(state, unitId, tx, ty, true);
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
                    int cellX, int cellY, bool mine) {
    UnitState* u = nullptr;
    for (UnitState& x : state.units)
        if (x.id == unitId) u = &x;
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
        if (buildingCenterAt(content.map, cellX, cellY, &bx, &by) &&
            isMineTile(content, content.map, bx, by)) {
            tx = bx;
            ty = by;
            ok = true;
        }
    } else {
        ok = isForestTile(content, content.map, cellX, cellY);
    }
    if (!ok) return false;

    u->harvestPhase = 0;
    u->harvestX = tx;
    u->harvestY = ty;
    u->harvestMine = mine;
    u->harvestTimer = 0;
    u->carryKind = -1;
    u->carryAmount = 0;
    u->targetId = -1;
    moveOrderInternal(state, unitId, tx, ty, true);
    return true;
}

// Прекращает добычу и возвращает обычный вид.
void cancelHarvest(SimState& state, int unitId) {
    for (UnitState& u : state.units) {
        if (u.id != unitId) continue;
        // Замах от рубки не должен оставаться: иначе юнит идёт с
        // «вытянутой рукой» (кадр удара).
        u.attackPhase = 0;
        u.attackTicksLeft = 0;
        // Если рабочий был внутри шахты, его надо вывести наружу: иначе он
        // останется невидимым и будет «ходить» из клетки рудника.
        if (u.inside) {
            int ex = u.harvestX;
            int ey = u.harvestY;
            for (int r = 1; r <= 4; ++r) {
                bool found = false;
                for (int dy = -r; dy <= r && !found; ++dy)
                    for (int dx = -r; dx <= r && !found; ++dx)
                        if (state.grid.free(u.harvestX + dx, u.harvestY + dy)) {
                            ex = u.harvestX + dx;
                            ey = u.harvestY + dy;
                            found = true;
                        }
                if (found) break;
            }
            u.x = ex * kCellUnits + kCellUnits / 2;
            u.y = ey * kCellUnits + kCellUnits / 2;
            u.inside = false;
        }
        dropCarryView(u);
        u.carryKind = -1;
        u.carryAmount = 0;
        u.harvestPhase = 0;
        u.harvestTimer = 0;
        u.harvestX = -1;
        u.harvestY = -1;
        if (u.action == UnitAction::Harvest) u.action = UnitAction::Idle;
    }
}

// Один шаг добычи. Описание состояний — в sim.h (поля harvest*).
void updateHarvest(SimState& state, const Content& content) {
    const ResourceData& rd = content.resources;
    const bool trace = std::getenv("BR_HARVEST_TRACE") != nullptr;

    for (UnitState& u : state.units) {
        // Приказ активен, пока задан источник; действие при ходьбе — Move,
        // поэтому ориентируемся на harvestX, а не на action.
        if (!u.alive || u.harvestX < 0) continue;

        // Фаза 0: дойти до источника.
        if (u.harvestPhase == 0) {
            // Дерево могло быть срублено другим рабочим — ищем соседнее.
            if (!u.harvestMine &&
                !isForestTile(content, content.map, u.harvestX, u.harvestY)) {
                int nx = -1;
                int ny = -1;
                if (findNearestSource(content, u.x / kCellUnits,
                                      u.y / kCellUnits, 24, false, &nx, &ny)) {
                    u.harvestX = nx;
                    u.harvestY = ny;
                    moveOrderInternal(state, u.id, nx, ny, true);
                } else {
                    u.harvestX = -1;
                    u.harvestY = -1;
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
            if (nearCell(u, u.harvestX, u.harvestY, srcNeed)) {
                u.harvestPhase = 1;
                u.harvestTimer = u.harvestMine ? rd.mineTicks : rd.chopTicks;
                u.action = UnitAction::Harvest;
                u.path.clear();
                // В шахту рабочий заходит внутрь: в оригинале он исчезает с
                // карты (WLiH: ZZ7 -> ZZ57, клетка обнуляется), а через
                // 15 тиков выходит уже с мешком (ZZ23).
                if (u.harvestMine) {
                    u.x = u.harvestX * kCellUnits + kCellUnits / 2;
                    u.y = u.harvestY * kCellUnits + kCellUnits / 2;
                    u.inside = true;
                }
            } else if (u.action != UnitAction::Move) {
                moveOrderInternal(state, u.id, u.harvestX, u.harvestY, true);
            }
            continue;
        }

        // Фаза 1: работа. По окончании берём груз и идём к зданию.
        if (u.harvestPhase == 1) {
            if (u.harvestTimer > 0) --u.harvestTimer;
            // Рубка: замах 4 тика из каждых 10 — видно, что рабочий рубит.
            if (!u.harvestMine) {
                const int period = 10;
                const int left = rd.chopTicks - u.harvestTimer;
                u.attackPhase = (left % period) < 4 ? 1 : 0;
            }
            if (u.harvestTimer > 0) continue;

            u.attackPhase = 0;
            u.attackTicksLeft = 0;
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
                        state.razedBuildings.push_back(b);
                        state.soundEvents.push_back(2); // DESTRY
                        state.events.push_back("шахта выработана");
                    }
                    break;
                }
                if (mineEmpty) {
                    // Пустая шахта: рабочий теряет цель и останавливается,
                    // а не бегает к ней вхолостую.
                    u.carryAmount = 0;
                    u.harvestX = -1;
                    u.harvestY = -1;
                    u.harvestPhase = 0;
                    u.harvestTimer = 0;
                    u.action = UnitAction::Idle;
                    u.inside = false;
                    u.path.clear();
                    continue;
                }
                // Выходим из шахты на свободную клетку рядом.
                int ex = u.harvestX;
                int ey = u.harvestY;
                for (int r = 1; r <= 4; ++r) {
                    bool found = false;
                    for (int dy = -r; dy <= r && !found; ++dy)
                        for (int dx = -r; dx <= r && !found; ++dx)
                            if (state.grid.free(u.harvestX + dx, u.harvestY + dy)) {
                                ex = u.harvestX + dx;
                                ey = u.harvestY + dy;
                                found = true;
                            }
                    if (found) break;
                }
                u.x = ex * kCellUnits + kCellUnits / 2;
                u.y = ey * kCellUnits + kCellUnits / 2;
                u.inside = false;
            }

            // Дерево срублено: игра поставит пень (тайл 6).
            if (!u.harvestMine)
                state.felledTrees.push_back(
                    FelledTree{u.harvestX, u.harvestY});
            putCarryView(u, content, u.harvestMine);

            int bx = -1;
            int by = -1;
            int bsize = 3;
            const bool found = findDropBuilding(state, content, u.owner,
                                                u.harvestMine ? "main" : "sawmill",
                                                u.x / kCellUnits, u.y / kCellUnits,
                                                &bx, &by, &bsize);
            if (!found) {
                // Приёмника нет: стоим с грузом, приказ не теряем.
                u.harvestTimer = 50;
                continue;
            }
            if (trace)
                std::printf("[добыча] %d взял %d, приёмник (%d,%d) размер %d\n", u.id,
                            u.carryAmount, bx, by, bsize);
            u.harvestPhase = 2;
            moveOrderInternal(state, u.id, bx, by, true);
            continue;
        }

        // Фаза 2: отнести груз и вернуться к источнику.
        if (u.harvestPhase == 2) {
            int bx = -1;
            int by = -1;
            int bsize = 3;
            const bool found = findDropBuilding(state, content, u.owner,
                                                u.harvestMine ? "main" : "sawmill",
                                                u.x / kCellUnits, u.y / kCellUnits,
                                                &bx, &by, &bsize);
            if (!found) continue;

            const int dropNeed = bsize / 2 + 1;
            if (trace && (state.tick % 200) == 0)
                std::printf("[добыча] %d: фаза 2 (%d,%d) -> (%d,%d) действие %d, путь %zu\n",
                            u.id, u.x / kCellUnits, u.y / kCellUnits, bx, by,
                            int(u.action), u.path.size());
            if (!nearCell(u, bx, by, dropNeed)) {
                if (u.action != UnitAction::Move)
                    moveOrderInternal(state, u.id, bx, by, true);
                continue;
            }

            if (trace)
                std::printf("[добыча] %d сдаёт %d у (%d,%d)\n", u.id, u.carryAmount,
                            bx, by);
            if (u.carryKind >= 0 && u.carryAmount > 0) {
                const int side = u.owner & 1;
                state.pools[std::size_t(side)].add(side, u.carryKind, u.carryAmount);
            }
            u.carryKind = -1;
            u.carryAmount = 0;
            dropCarryView(u);

            u.harvestPhase = 0;
            // Дерево могло быть срублено, пока рабочий нёс груз.
            if (!u.harvestMine &&
                !isForestTile(content, content.map, u.harvestX, u.harvestY)) {
                int nx = -1;
                int ny = -1;
                if (findNearestSource(content, u.x / kCellUnits,
                                      u.y / kCellUnits, 24, false, &nx, &ny)) {
                    u.harvestX = nx;
                    u.harvestY = ny;
                } else {
                    u.harvestX = -1;
                    u.harvestY = -1;
                    u.action = UnitAction::Idle;
                    continue;
                }
            }
            moveOrderInternal(state, u.id, u.harvestX, u.harvestY, true);
        }
    }
}

}  // namespace br
