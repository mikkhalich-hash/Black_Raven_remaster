// game/cli_tests — автономные проверки: реализация.
//
// Подробное описание — в game/cli_tests.h.
//
// Зависимости: core, game/keys, game/selection.
#include "game/cli_tests.h"
#include "game/test_temp.h"

#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/group.h"
#include "core/fog.h"
#include "core/resources.h"
#include "core/sim.h"
#include "data/game_content.h"
#include "render/sound.h"
#include "ui/menu.h"
#include "ui/settings.h"
#include "ui/research.h"
#include "ui/missions.h"
#include "ui/debug_menu.h"
#include "ui/hud.h"
#include "render/world_view.h"
#include "core/tech.h"
#include "core/map.h"
#include "game/keys.h"
#include "game/selection.h"

namespace {

// Ищет юнита по id (для отладочных проверок).
//
// Вход: state; id.
// Выход: указатель на юнита или nullptr.
const br::UnitState* FindUnit(const br::SimState& state, int id) {
    for (const br::UnitState& u : state.units)
        if (u.id == id) return &u;
    return nullptr;
}

// Регрессия: рабочие у узкого прохода не должны осциллировать между
// клетками сброса у склада. Симптом: двое рабочих попеременно
// перехватывают равноудалённые клетки периметра, упираются в союзников
// и перестраивают маршрут по кругу.
//
// Проверка: 4 крестьянина рубят лес через узкий проход у базы (46, 37)
// на level_human_02.json. Все должны сдать дерево, а цель сброса
// (targetX/targetY в фазе 2) не должна переключаться чаще kMaxFlips.
//
// Возврат: true при успехе; false при провале (печатает диагностику).
bool testNarrowPassageHarvestNoLoop() {
    // Константы теста. При изменении данных карты или ресурсов —
    // пересмотреть числа.
    constexpr std::uint32_t kSeed = 42u;
    constexpr int kMaxTicks = 1800;        // 36 с при 1/50 — с запасом
    constexpr int kMaxFlipsPerWorker = 4;  // 2 полных обхода туда-обратно
    constexpr int kHarvestX = 41;
    constexpr int kHarvestY = 41;

    br::Content content;
    std::string err = br::data::loadGameContent(
        "assets/manifest.json",
        "assets/levels/level_human_02.json", content);
    if (!err.empty()) {
        std::fprintf(stderr,
                     "testNarrowPassageHarvestNoLoop: %s\n", err.c_str());
        return false;
    }

    br::SimState sim = br::initSim(content, kSeed);
    sim.aiEnabled = 0;

    const int side = sim.playerSide;
    const int woodKind = content.resources.woodIndex;
    const int initialWood =
        sim.pools[std::size_t(side)].amount(side, woodKind);

    // Собираем всех рабочих стороны: на level_human_02.json их
    // обычно двое. Добавляем ещё двух рядом с базой (46, 37), чтобы
    // проверить именно узкий проход, а не свободный периметр.
    std::vector<int> workers;
    for (const br::UnitState& u : sim.units)
        if (u.alive && u.owner == side && u.type == 0)
            workers.push_back(u.id);

    const int extraCoords[2][2] = {{44, 37}, {44, 38}};
    for (int i = 0; i < 2; ++i) {
        br::UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = side;
        w.x = extraCoords[i][0] * br::kCellUnits + br::kCellUnits / 2;
        w.y = extraCoords[i][1] * br::kCellUnits + br::kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        w.action = br::UnitAction::Idle;
        sim.units.push_back(w);
        workers.push_back(w.id);
    }
    sim.rebuildOccupancy();

    const int assigned = br::orderGroupHarvestAt(
        sim, content, workers, kHarvestX, kHarvestY, nullptr);
    if (assigned != int(workers.size())) {
        std::fprintf(stderr,
                     "testNarrowPassageHarvestNoLoop: назначено %d из %zu\n",
                     assigned, workers.size());
        return false;
    }

    // Отслеживаем смены цели сброса по id, а не по индексу в sim.units:
    // массив units может переупорядочиваться при удалении трупов.
    std::unordered_map<int, std::pair<int, int>> prevTarget;
    std::unordered_map<int, int> targetFlips;

    const int expectedGain =
        int(workers.size()) * content.resources.woodPerTrip;
    bool deliveredAll = false;

    for (int t = 0; t < kMaxTicks; ++t) {
        br::stepSim(sim, content);
        // applyFelledTrees не вызывается из stepSim (pre-check):
        // без явного вызова пень не ставится, дерево остаётся «лесом»,
        // и рабочий может вернуться к тому же дереву — тест не проверит
        // исчерпание источника.
        br::applyFelledTrees(sim, content);

        for (const br::UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const br::UnitSprite* sp = content.catalog.byId(u.type);
            if (!sp || sp->role != "worker") continue;

            if (u.harvestPhase == 2 && u.targetX >= 0 && u.targetY >= 0) {
                auto it = prevTarget.find(u.id);
                if (it != prevTarget.end()) {
                    if (it->second.first != u.targetX ||
                        it->second.second != u.targetY) {
                        ++targetFlips[u.id];
                    }
                }
                prevTarget[u.id] = {u.targetX, u.targetY};
            } else {
                prevTarget.erase(u.id);
            }
        }

        const int curWood =
            sim.pools[std::size_t(side)].amount(side, woodKind);
        if (curWood >= initialWood + expectedGain) {
            deliveredAll = true;
            break;
        }
    }

    if (!deliveredAll) {
        std::fprintf(stderr,
                     "testNarrowPassageHarvestNoLoop: рабочие не сдали "
                     "ресурс за %d тиков (дерево %d, ожидалось >= %d)\n",
                     kMaxTicks,
                     sim.pools[std::size_t(side)].amount(side, woodKind),
                     initialWood + expectedGain);
        return false;
    }

    for (const auto& [id, flips] : targetFlips) {
        if (flips > kMaxFlipsPerWorker) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: юнит %d зациклился "
                         "при сдаче груза (%d переключений цели, максимум %d)\n",
                         id, flips, kMaxFlipsPerWorker);
            return false;
        }
    }

    // ---- Сценарий: клетка периметра свободна, но проход к ней перекрыт ----
    // Стоящие союзные бойцы окружают склад кольцом; клетки периметра
    // свободны, но findPath до них не проходит. Старый pickDropoffCell
    // отправлял рабочего в обход, и тот бегал вокруг препятствия.
    {
        br::SimState blockedSim = br::initSim(content, kSeed);
        blockedSim.aiEnabled = 0;
        blockedSim.units.clear();
        blockedSim.buildings.clear();

        const br::BuildingInfo* mainInfo =
            content.rules.buildingByKey("main");
        if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
        if (!mainInfo) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: нет main-здания\n");
            return false;
        }

        const int w = blockedSim.grid.width;
        const int h = blockedSim.grid.height;
        const int bx = w / 2;
        const int by = h / 2;
        if (bx < 12 || by < 12 || bx + 12 >= w || by + 12 >= h) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: карта мала (%dx%d)\n",
                         w, h);
            return false;
        }
        // Открытая площадка вокруг склада: статические препятствия не мешают.
        for (int y = by - 10; y <= by + 10; ++y)
            for (int x = bx - 10; x <= bx + 10; ++x)
                blockedSim.grid.blocked[std::size_t(y) *
                                            std::size_t(blockedSim.grid.width) +
                                        std::size_t(x)] = 0;

        br::BuildingState mainB;
        mainB.id = blockedSim.nextBuildingId++;
        mainB.type = mainInfo->id;
        mainB.owner = side;
        mainB.size = mainInfo->size;
        mainB.hp = mainInfo->health;
        mainB.alive = true;
        mainB.cx = bx;
        mainB.cy = by;
        blockedSim.buildings.push_back(mainB);

        br::UnitState worker;
        worker.id = blockedSim.nextUnitId++;
        worker.type = 0;
        worker.owner = side;
        worker.hp = 50;
        worker.alive = true;
        worker.action = br::UnitAction::Idle;
        worker.x = (bx + 6) * br::kCellUnits + br::kCellUnits / 2;
        worker.y = by * br::kCellUnits + br::kCellUnits / 2;
        worker.harvestPhase = 2;   // несёт груз к складу
        worker.carryKind = woodKind;
        worker.carryAmount = content.resources.woodPerTrip;
        worker.harvestX = -1;
        worker.harvestY = -1;
        worker.targetX = -1;
        worker.targetY = -1;
        const int workerId = worker.id;
        blockedSim.units.push_back(worker);

        // Кольцо стоящих бойцов на радиусе 3 вокруг склада.
        std::vector<int> blockers;
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != 3) continue;
                br::UnitState b;
                b.id = blockedSim.nextUnitId++;
                b.type = 4;
                b.owner = side;
                b.hp = 70;
                b.alive = true;
                b.action = br::UnitAction::Idle;
                b.x = (bx + dx) * br::kCellUnits + br::kCellUnits / 2;
                b.y = (by + dy) * br::kCellUnits + br::kCellUnits / 2;
                blockedSim.units.push_back(b);
                blockers.push_back(b.id);
            }
        blockedSim.rebuildOccupancy();

        br::stepSim(blockedSim, content);
        const br::UnitState* wu = blockedSim.findUnit(workerId);
        if (!wu || wu->action != br::UnitAction::Idle || wu->timer != 15) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: рабочий с грузом "
                         "не ждёт перекрытый проход (action %d, timer %d)\n",
                         wu ? int(wu->action) : -1, wu ? wu->timer : -1);
            return false;
        }

        // Войска отходят — путь освобождается, груз сразу сдаётся.
        for (int id : blockers) {
            br::UnitState* b = blockedSim.findUnit(id);
            if (b) {
                b->alive = false;
                b->hp = 0;
            }
        }
        blockedSim.rebuildOccupancy();
        const int woodBefore =
            blockedSim.pools[std::size_t(side)].amount(side, woodKind);
        bool delivered = false;
        for (int t = 0; t < 400 && !delivered; ++t) {
            br::stepSim(blockedSim, content);
            if (blockedSim.pools[std::size_t(side)].amount(side, woodKind) >
                woodBefore)
                delivered = true;
        }
        if (!delivered) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: после ухода войск "
                         "груз так и не сдан\n");
            return false;
        }
    }

    // ---- Сценарий: крестьянин с золотом застрял у входа в шахту ----
    // Проход к складу перекрыт, но рабочий стоит на входе в рудник.
    // Он должен отойти на 3..5 клеток от шахты, освободив вход, а после
    // освобождения коридора — сдать золото.
    {
        br::SimState mineSim = br::initSim(content, kSeed);
        mineSim.aiEnabled = 0;
        mineSim.units.clear();
        mineSim.buildings.clear();

        const br::BuildingInfo* mainInfo =
            content.rules.buildingByKey("main");
        if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
        if (!mainInfo) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: нет main-здания "
                         "для шахты\n");
            return false;
        }
        const int w = mineSim.grid.width;
        const int h = mineSim.grid.height;
        const int bx = w / 2;
        const int by = h / 2;
        const int mx = bx - 8;
        if (mx < 6 || bx < 12 || by < 12 || w < 24 || h < 24) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: карта мала (%dx%d)\n",
                         w, h);
            return false;
        }
        for (int y = by - 12; y <= by + 12; ++y)
            for (int x = mx - 6; x <= bx + 12; ++x) {
                if (x < 0 || y < 0 || x >= w || y >= h) continue;
                mineSim.grid.blocked[std::size_t(y) *
                                         std::size_t(mineSim.grid.width) +
                                     std::size_t(x)] = 0;
            }

        br::BuildingState mainB;
        mainB.id = mineSim.nextBuildingId++;
        mainB.type = mainInfo->id;
        mainB.owner = side;
        mainB.size = mainInfo->size;
        mainB.hp = mainInfo->health;
        mainB.alive = true;
        mainB.cx = bx;
        mainB.cy = by;
        mineSim.buildings.push_back(mainB);

        br::UnitState worker;
        worker.id = mineSim.nextUnitId++;
        worker.type = 0;
        worker.owner = side;
        worker.hp = 50;
        worker.alive = true;
        worker.action = br::UnitAction::Idle;
        worker.x = (mx + 2) * br::kCellUnits + br::kCellUnits / 2;
        worker.y = by * br::kCellUnits + br::kCellUnits / 2;
        worker.harvestMine = true;
        worker.harvestPhase = 2;
        worker.harvestX = mx;
        worker.harvestY = by;
        worker.carryKind = content.resources.moneyIndex;
        worker.carryAmount = content.resources.moneyPerTrip;
        worker.targetX = -1;
        worker.targetY = -1;
        const int workerId = worker.id;
        mineSim.units.push_back(worker);

        std::vector<int> blockers;
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx) {
                if (std::max(std::abs(dx), std::abs(dy)) != 3) continue;
                br::UnitState b;
                b.id = mineSim.nextUnitId++;
                b.type = 4;
                b.owner = side;
                b.hp = 70;
                b.alive = true;
                b.action = br::UnitAction::Idle;
                b.x = (bx + dx) * br::kCellUnits + br::kCellUnits / 2;
                b.y = (by + dy) * br::kCellUnits + br::kCellUnits / 2;
                mineSim.units.push_back(b);
                blockers.push_back(b.id);
            }
        mineSim.rebuildOccupancy();

        br::stepSim(mineSim, content);
        const br::UnitState* wu = mineSim.findUnit(workerId);
        const bool aside =
            wu && wu->action == br::UnitAction::Move &&
            wu->targetX >= 0 && wu->targetY >= 0 &&
            std::max(std::abs(wu->targetX - mx),
                     std::abs(wu->targetY - by)) >= 3 &&
            std::max(std::abs(wu->targetX - mx),
                     std::abs(wu->targetY - by)) <= 5;
        if (!aside) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: крестьянин с золотом "
                         "не отошёл от входа в шахту "
                         "(action %d, target %d,%d)\n",
                         wu ? int(wu->action) : -1, wu ? wu->targetX : -1,
                         wu ? wu->targetY : -1);
            return false;
        }

        for (int id : blockers) {
            br::UnitState* b = mineSim.findUnit(id);
            if (b) {
                b->alive = false;
                b->hp = 0;
            }
        }
        mineSim.rebuildOccupancy();
        const int moneyBefore = mineSim.pools[std::size_t(side)].amount(
            side, content.resources.moneyIndex);
        bool delivered = false;
        for (int t = 0; t < 600 && !delivered; ++t) {
            br::stepSim(mineSim, content);
            if (mineSim.pools[std::size_t(side)].amount(
                    side, content.resources.moneyIndex) > moneyBefore)
                delivered = true;
        }
        if (!delivered) {
            std::fprintf(stderr,
                         "testNarrowPassageHarvestNoLoop: золото так и не "
                         "сдано после освобождения коридора\n");
            return false;
        }
    }
    return true;
}

int run_group(br::Content& content, std::uint32_t simSeed) {

        // Групповой приказ: несколько юнитов должны встать строем, а не
        // друг на друга.
        br::SimState sim = br::initSim(content, simSeed);
        std::vector<int> ids;
        for (const br::UnitState& u : sim.units) {
            if (u.alive && u.owner == 0 && ids.size() < 5) ids.push_back(u.id);
        }
        if (ids.size() < 2) {
            std::printf("группа: мало юнитов на карте\n");
            return 1;
        }

        const int goalX = 50;
        const int goalY = 25;
        const int given = br::orderGroupMove(sim, ids, goalX, goalY);
        std::printf("группа: юнитов %zu, приказ получили %d, цель (%d,%d)\n",
                    ids.size(), given, goalX, goalY);
        for (int id : ids) {
            for (const br::UnitState& u : sim.units)
                if (u.id == id)
                    std::printf("  юнит %d: цель (%d,%d), маршрут %zu\n",
                                id, u.targetX, u.targetY, u.path.size());
        }

        // Ждём «все Idle» с таймаутом: жёсткий лимит ломался бы на больших
        // картах, а бесконечный цикл — на баге в движении.
        constexpr int kMaxTicks = 1500;
        int ticks = 0;
        for (; ticks < kMaxTicks; ++ticks) {
            br::stepSim(sim, content);
            bool allIdle = true;
            for (int id : ids) {
                const br::UnitState* u = FindUnit(sim, id);
                if (u && u->action != br::UnitAction::Idle) allIdle = false;
            }
            if (allIdle) break;
        }
        if (ticks == kMaxTicks)
            std::printf("  предупреждение: не все дошли за %d тиков\n",
                        kMaxTicks);

        // Проверка: все дошли и стоят в разных клетках.
        int arrived = 0;
        std::vector<std::pair<int, int>> cells;
        bool stacked = false;
        for (int id : ids) {
            const br::UnitState* u = FindUnit(sim, id);
            if (!u) continue;
            const int cx = u->x / br::kCellUnits;
            const int cy = u->y / br::kCellUnits;
            std::printf("  юнит %d: (%d,%d), действие %d\n", id, cx, cy,
                        int(u->action));
            if (u->action == br::UnitAction::Idle) ++arrived;
            for (const auto& c : cells)
                if (c.first == cx && c.second == cy) stacked = true;
            cells.emplace_back(cx, cy);
        }
        std::printf("  дошли: %d из %zu, наложение клеток: %s\n",
                    arrived, ids.size(), stacked ? "ЕСТЬ" : "нет");
        return (arrived == int(ids.size()) && !stacked) ? 0 : 1;
    
}

int run_fight(br::Content& content, std::uint32_t simSeed) {

        // Бой: двое своих против одного чужого; проверяем, что враг погиб,
        // и что прогон воспроизводим.
        br::SimState sim = br::initSim(content, simSeed);

        // Свои — первые два живых юнита стороны 0, враг — первый стороны 1.
        std::vector<int> mine;
        int foe = -1;
        // Берём только тех, кто вообще способен нанести урон: у крестьян
        // сила удара 0, и бой с ними заканчивается ничем.
        for (const br::UnitState& u : sim.units) {
            if (!u.alive) continue;
            const br::UnitStats* st = content.rules.unit(u.type);
            const bool canHurt = st && (st->attack > 0 || st->shotDamage > 0);
            if (u.owner == 0 && canHurt && mine.size() < 2) mine.push_back(u.id);
            if (u.owner == 1 && foe < 0) foe = u.id;
        }
        if (mine.empty() || foe < 0) {
            std::printf("бой: нет подходящих юнитов\n");
            return 1;
        }

        // Враг теперь сам нападает на подошедших (охрана, ksSCAN), поэтому
        // дуэль должна быть заведомо решаемой: ослабляем цель до 20 HP.
        // Иначе тест зависел бы от того, кто первым успел ударить.
        constexpr int kFoeStartHp = 20;
        for (br::UnitState& u : sim.units)
            if (u.id == foe) {
                u.hp = kFoeStartHp;
                u.defense = 0;
            }

        const int foeHpStart = kFoeStartHp;

        // Изолируем дуэль: иначе новая логика ближнего боя может
        // переключить атакующего на другого врага рядом.
        for (br::UnitState& u : sim.units)
            if (u.owner == 1 && u.id != foe) u.alive = false;

        for (int id : mine) br::orderAttack(sim, id, foe);
        std::printf("бой: %zu своих атакуют юнит %d (здоровье %d)\n",
                    mine.size(), foe, foeHpStart);

        int ticks = 0;
        for (; ticks < 3000; ++ticks) {
            br::stepSim(sim, content);
            const br::UnitState* t = nullptr;
            for (const br::UnitState& u : sim.units)
                if (u.id == foe) t = &u;
            if (!t || !t->alive) break;
        }

        // Охрана: свободный враг должен сам взять цель, если свой юнит
        // стоит рядом (раньше создания не реагировали вообще).
        {
            br::SimState g = br::initSim(content, simSeed);
            int foeGuard = -1;
            int myGuard = -1;
            for (const br::UnitState& u : g.units) {
                const br::UnitStats* gst = content.rules.unit(u.type);
                if (!gst || gst->attack <= 0) continue;
                if (u.owner == 1 && foeGuard < 0) foeGuard = u.id;
                if (u.owner == 0 && myGuard < 0) myGuard = u.id;
            }
            if (foeGuard >= 0 && myGuard >= 0) {
                for (br::UnitState& u : g.units) {
                    if (u.id != myGuard) continue;
                    for (const br::UnitState& f : g.units)
                        if (f.id == foeGuard) {
                            u.x = f.x + br::kCellUnits;
                            u.y = f.y;
                        }
                }
                for (int k = 0; k < 10; ++k) br::stepSim(g, content);
                bool engaged = false;
                for (const br::UnitState& u : g.units)
                    if (u.id == foeGuard && u.targetId >= 0) engaged = true;
                std::printf("  охрана: враг взял цель %s\n", engaged ? "да" : "нет");
                if (!engaged) {
                    std::printf("бой: охрана не сработала\n");
                    return 1;
                }
            }
        }

        const br::UnitState* t = nullptr;
        for (const br::UnitState& u : sim.units)
            if (u.id == foe) t = &u;
        std::printf("  через %d тиков: враг %s, здоровье %d\n", ticks + 1,
                    (t && t->alive) ? "жив" : "погиб", t ? t->hp : 0);

        const bool dead = !t || !t->alive;

        // Труп должен исчезнуть из списка через kCorpseTicks.
        // Фазы гниения: печатаем вид трупа через каждые 60 тиков.
        for (int extra = 0; extra < 240; extra += 60) {
            for (const br::UnitState& x : sim.units)
                if (!x.alive)
                    std::printf("  через %d: тело %d, фаза %d, осталось %d\n",
                                extra, x.id, x.corpseView, x.corpseTicks);
            for (int k = 0; k < 60; ++k) br::stepSim(sim, content);
        }

        const std::size_t before = sim.units.size();
        for (int extra = 0; extra < 80; ++extra) br::stepSim(sim, content);
        const std::size_t after = sim.units.size();
        std::printf("  юнитов в списке: %zu -> %zu (труп убран: %s)\n",
                    before, after, after < before ? "да" : "нет");

        std::printf("  %s\n", dead ? "враг уничтожен" : "враг выжил");
        return (dead && after < before) ? 0 : 1;
    
}

int run_area(br::Content& content, std::uint32_t simSeed) {

        // Проверка урона по площади: катапульта бьёт по 3x3, в эпицентре
        // втрое. Сцена собирается вручную: один свой становится
        // катапультой, три врага ставятся кучно рядом.
        br::SimState sim = br::initSim(content, simSeed);

        int gunId = -1;
        for (const br::UnitState& u : sim.units)
            if (u.alive && u.owner == 0) { gunId = u.id; break; }
        if (gunId < 0) {
            std::printf("площадь: нет своего юнита\n");
            return 1;
        }

        // Катапульта: снаряд 6, урон 73, площадь.
        std::vector<int> foeIds;
        int gunX = 0;
        int gunY = 0;
        for (br::UnitState& u : sim.units) {
            if (u.id == gunId) {
                u.type = 7;
                u.hp = 200;
                gunX = u.x;
                gunY = u.y;
            }
        }
        for (br::UnitState& u : sim.units) {
            if (!u.alive || u.owner != 1) continue;
            if (foeIds.size() >= 3) break;
            const int slot = int(foeIds.size());
            u.x = gunX + (3 + slot) * br::kCellUnits;
            u.y = gunY;
            u.hp = 70;
            // Сцена проверяет только урон по площади: враги стоят на месте.
            // Action=Attack без цели не даёт updateCombat автоматически
            // перехватить цель и увести врага в мёртвую зону катапульты.
            u.action = br::UnitAction::Attack;
            u.targetId = -1;
            u.targetBuildingId = -1;
            u.targetX = -1;
            u.targetY = -1;
            u.path.clear();
            u.pathIndex = 0;
            foeIds.push_back(u.id);
        }
        if (foeIds.size() < 2) {
            std::printf("площадь: мало врагов\n");
            return 1;
        }

        // Уводим остальных своих из зоны 3x3: иначе катапульта законно
        // отказывается стрелять по своим (friendly fire).
        for (br::UnitState& u : sim.units) {
            if (!u.alive || u.owner != 0 || u.id == gunId) continue;
            u.x = 1 * br::kCellUnits + br::kCellUnits / 2;
            u.y = 1 * br::kCellUnits + br::kCellUnits / 2;
            u.targetId = -1;
            u.action = br::UnitAction::Idle;
        }

        int cx = 0;
        int cy = 0;
        for (const br::UnitState& u : sim.units)
            if (u.id == foeIds[0]) { cx = u.x / br::kCellUnits; cy = u.y / br::kCellUnits; }
        std::printf("площадь: катапульта бьёт по (%d,%d), врагов рядом %zu\n",
                    cx, cy, foeIds.size());

        br::orderAttack(sim, gunId, foeIds[0]);
        for (int t = 0; t < 600; ++t) br::stepSim(sim, content);

        int damaged = 0;
        for (int id : foeIds) {
            bool found = false;
            for (const br::UnitState& u : sim.units) {
                if (u.id != id) continue;
                found = true;
                std::printf("  враг %d: здоровье %d\n", id, u.hp);
                if (u.hp < 70) ++damaged;
            }
            // Юнита нет в списке — значит погиб и труп уже убран.
            if (!found) {
                std::printf("  враг %d: уничтожен\n", id);
                ++damaged;
            }
        }
        std::printf("  задето врагов: %d из %zu\n", damaged, foeIds.size());
        return damaged >= 2 ? 0 : 1;
    
}

int run_answer(br::Content& content, std::uint32_t simSeed) {

        // Ответный удар: свой бьёт врага, враг должен ответить.
        br::SimState sim = br::initSim(content, simSeed);

        int mineId = -1;
        int foeId = -1;
        for (const br::UnitState& u : sim.units) {
            if (!u.alive) continue;
            if (u.owner == 0 && mineId < 0) mineId = u.id;
            if (u.owner == 1 && foeId < 0) foeId = u.id;
        }
        if (mineId < 0 || foeId < 0) {
            std::printf("ответ: нет пары юнитов\n");
            return 1;
        }

        // Оба — мечники: у крестьян удар 0, проверка ничего бы не показала.
        int mineX = 0;
        int mineY = 0;
        for (br::UnitState& u : sim.units) {
            if (u.id == mineId) {
                u.type = 4; u.hp = 70;
                mineX = u.x; mineY = u.y;
            }
            if (u.id == foeId) {
                u.type = 4; u.hp = 70;
                u.x = mineX + br::kCellUnits;
                u.y = mineY;
            }
        }

        std::printf("ответ: юнит %d (HP 70) бьёт юнит %d (HP 70)\n", mineId, foeId);
        br::orderAttack(sim, mineId, foeId);

        // Ответный удар должен успеть пройти хотя бы раз. 150 тиков —
        // с запасом на замах (strike_ticks 27) и восстановление
        // (after_strike_ticks 31) у обоих участников дуэли.
        // Ранний выход по одному лишь foeAnswered нельзя: флаг означает
        // захват цели, а не нанесённый урон.
        constexpr int kAnswerWindow = 150;
        bool foeAnswered = false;
        for (int t = 0; t < kAnswerWindow; ++t) {
            br::stepSim(sim, content);
            for (const br::UnitState& u : sim.units)
                if (u.id == foeId && u.alive && u.targetId == mineId)
                    foeAnswered = true;
        }

        int mineHp = 0;
        int foeHp = 0;
        for (const br::UnitState& u : sim.units) {
            if (u.id == mineId) mineHp = u.hp;
            if (u.id == foeId) foeHp = u.hp;
        }
        std::printf("  враг ответил: %s\n", foeAnswered ? "да" : "нет");
        std::printf("  своё HP 70 -> %d, вражеское HP 70 -> %d\n", mineHp, foeHp);
        const bool bothHurt = (mineHp < 70) && (foeHp < 70);
        std::printf("  %s\n", bothHurt ? "оба получили урон" : "ответа не было");
        return (foeAnswered && bothHurt) ? 0 : 1;
    
}

int run_edge(br::Content& content, std::uint32_t simSeed) {

        // Пограничные случаи поведения: что запрещено, что разрешено.
        br::SimState sim = br::initSim(content, simSeed);
        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        int mine = -1, mine2 = -1, foe = -1;
        for (const br::UnitState& u : sim.units) {
            if (!u.alive) continue;
            if (u.owner == 0) {
                if (mine < 0) mine = u.id;
                else if (mine2 < 0) mine2 = u.id;
            } else if (foe < 0) {
                foe = u.id;
            }
        }
        if (mine < 0 || foe < 0) {
            std::printf("края: нет юнитов для проверки\n");
            return 1;
        }

        // 1. Приказ в непроходимую клетку (лес) — отказ.
        int blockX = -1, blockY = -1;
        for (int y = 0; y < int(content.map.height) && blockY < 0; ++y)
            for (int x = 0; x < int(content.map.width); ++x)
                if (!sim.grid.free(x, y)) { blockX = x; blockY = y; break; }
        if (blockX < 0)
            std::printf("  нет непроходимых клеток — проверка 1 пропущена\n");
        else
            check("приказ в непроходимую клетку отклонён",
                  !br::orderMove(sim, mine, blockX, blockY));

        // 2. Атака своего — отказ.
        if (mine2 >= 0) {
            check("атака своего юнита отклонена",
                  !br::orderAttack(sim, mine, mine2));
        } else {
            std::printf("  нет второго своего — проверка 2 пропущена\n");
        }

        // 3. Атака врага — принята.
        // foe >= 0 гарантирован проверкой выше (return 1 при foe < 0).
        check("атака врага принята", br::orderAttack(sim, mine, foe));

        // 4. Приказ идти на клетку, занятую своим: юнит не встанет в неё.
        if (mine2 >= 0) {
            int ox = 0, oy = 0;
            for (const br::UnitState& u : sim.units)
                if (u.id == mine2) { ox = u.x / br::kCellUnits; oy = u.y / br::kCellUnits; }
            br::orderMove(sim, mine, ox, oy);
            for (int t = 0; t < 400; ++t) br::stepSim(sim, content);
            bool same = false;
            for (const br::UnitState& u : sim.units)
                if (u.id == mine && u.x / br::kCellUnits == ox &&
                    u.y / br::kCellUnits == oy)
                    same = true;
            check("юнит не встал в клетку своего", !same);
        }

        // 5. Враг не пропускает: ставим врага вплотную и проверяем,
        //    что свой не окажется в его клетке.
        int fx = 0, fy = 0;
        for (br::UnitState& u : sim.units) {
            if (u.id != mine) continue;
            for (br::UnitState& f : sim.units) {
                if (f.id != foe) continue;
                f.x = u.x + br::kCellUnits;
                f.y = u.y;
                fx = f.x / br::kCellUnits;
                fy = f.y / br::kCellUnits;
            }
        }
        br::orderMove(sim, mine, fx, fy);
        for (int t = 0; t < 300; ++t) br::stepSim(sim, content);
        bool inside = false;
        for (const br::UnitState& u : sim.units)
            if (u.id == mine && u.x / br::kCellUnits == fx &&
                u.y / br::kCellUnits == fy)
                inside = true;
        check("свой не вошёл в клетку врага", !inside);

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_raise(br::Content& content, std::uint32_t simSeed) {

        // Оживление трупа: некромант поднимает скелета из трупа рядом.
        br::SimState sim = br::initSim(content, simSeed);
        int mageId = -1;
        int foeId = -1;
        for (const br::UnitState& u : sim.units) {
            if (!u.alive) continue;
            if (u.owner == 0 && mageId < 0) mageId = u.id;
            if (u.owner == 1 && foeId < 0) foeId = u.id;
        }
        if (mageId < 0 || foeId < 0) {
            std::printf("оживление: нет пары юнитов\n");
            return 1;
        }

        int mageX = 0;
        int mageY = 0;
        for (br::UnitState& u : sim.units) {
            if (u.id == mageId) {
                u.type = 14;          // некромант
                u.mana = 64;
                u.hp = 50;
                mageX = u.x;
                mageY = u.y;
            }
            if (u.id == foeId) {
                // Кладём труп рядом: как будто врага только что убили.
                u.x = mageX + br::kCellUnits;
                u.y = mageY;
                u.hp = 0;
                u.alive = false;
                u.action = br::UnitAction::Dead;
                u.corpseView = 7;     // труп кунга, первая фаза
                u.corpseTicks = 70;
            }
        }

        int nonMageId = -1;
        for (br::UnitState& u : sim.units) {
            if (!u.alive || u.owner != 0 || u.id == mageId) continue;
            u.type = 4;   // мечник: raise_dead нет
            nonMageId = u.id;
            break;
        }
        if (nonMageId >= 0 &&
            br::orderRaise(sim, content, nonMageId, foeId)) {
            std::printf("  ошибка: не-маг получил приказ оживления\n");
            return 1;
        }

        std::printf("оживление: некромант %d, труп %d\n", mageId, foeId);
        if (!br::orderRaise(sim, content, mageId, foeId)) {
            std::printf("  приказ отклонён\n");
            return 1;
        }

        int skeletons = 0;
        int mageMana = 0;
        for (int t = 0; t < 200; ++t) {
            br::stepSim(sim, content);
            for (const std::string& ev : sim.events) std::printf("  %s\n", ev.c_str());
            sim.events.clear();
        }
        for (const br::UnitState& u : sim.units) {
            if (u.type == 19 && u.alive) {
                ++skeletons;
                std::printf("  скелет %d: сторона %d, HP %d, в (%d,%d)\n", u.id,
                            u.owner, u.hp, u.x / br::kCellUnits,
                            u.y / br::kCellUnits);
            }
            if (u.id == mageId) mageMana = u.mana;
        }
        bool corpseGone = true;
        for (const br::UnitState& u : sim.units)
            if (u.id == foeId && u.corpseView >= 0) corpseGone = false;

        std::printf("  мана некроманта: %d\n", mageMana);
        std::printf("  труп израсходован: %s\n", corpseGone ? "да" : "нет");
        std::printf("  скелетов: %d\n", skeletons);
        // Мана после заклинания: 64 - 60 = 4, плюс регенерация +1 за 6 тиков
        // (за 200 тиков её набегает около 33). Проверяем диапазон, а не
        // точное число: регенерация — часть спецификации.
        return (skeletons == 1 && corpseGone && mageMana >= 4 && mageMana <= 44)
                   ? 0
                   : 1;
    
}

int run_fog(br::Content& content, std::uint32_t simSeed) {
    br::MapData& map = content.map;

        // Проверка видимости: считаем открытые клетки до и после похода.
        br::SimState s2 = br::initSim(content, simSeed);
        const int side = content.mission.human;
        br::FogState f;
        if (!br::initFog(f, map.width, map.height)) {
            // Карта не влезает в kMaxMapDim — это не баг тумана,
            // а отсутствие подходящей карты. Пропуск, не провал.
            std::printf("туман: карта %dx%d не влезает в kMaxMapDim=%d — "
                        "пропуск\n",
                        int(map.width), int(map.height), br::kMaxMapDim);
            return 0;
        }
        br::updateFog(f, s2, content.rules, side);

        int vis = 0;
        int seen = 0;
        for (int y = 0; y < map.height; ++y)
            for (int x = 0; x < map.width; ++x) {
                if (br::fogVisible(f, x, y)) ++vis;
                if (br::fogSeen(f, x, y)) ++seen;
            }
        std::printf("туман: видно %d клеток, открыто %d\n", vis, seen);

        // Ведём первого своего юнита на 6 клеток вправо и смотрим снова.
        int uid = -1;
        int tx = 0;
        int ty = 0;
        for (const br::UnitState& u : s2.units)
            if (u.alive && u.owner == side) {
                uid = u.id;
                tx = u.x / br::kCellUnits + 6;
                ty = u.y / br::kCellUnits;
                break;
            }
        if (uid >= 0 && br::orderMove(s2, uid, tx, ty)) {
            for (int t = 0; t < 200; ++t) br::stepSim(s2, content);
            br::updateFog(f, s2, content.rules, side);
            int vis2 = 0;
            int seen2 = 0;
            for (int y = 0; y < map.height; ++y)
                for (int x = 0; x < map.width; ++x) {
                    if (br::fogVisible(f, x, y)) ++vis2;
                    if (br::fogSeen(f, x, y)) ++seen2;
                }
            std::printf("после похода: видно %d, открыто %d\n", vis2, seen2);
            std::printf("  открытых стало больше: %s\n",
                        seen2 > seen ? "да" : "нет");
            return (seen2 > seen && vis2 > 0) ? 0 : 1;
        }
        return vis > 0 ? 0 : 1;
    
}

int run_idle(br::Content& content, std::uint32_t simSeed) {

        // Стоящий юнит должен медленно поворачиваться, не сходя с места.
        br::SimState sim = br::initSim(content, simSeed);
        int uid = -1;
        int startX = 0;
        int startY = 0;
        int startDir = 0;
        for (const br::UnitState& u : sim.units) {
            if (!u.alive) continue;
            uid = u.id;
            startX = u.x;
            startY = u.y;
            startDir = u.direction;
            break;
        }
        if (uid < 0) {
            std::printf("оглядывание: нет юнита\n");
            return 1;
        }

        // Оглядывание медленное (шаг 40..70 тиков, пауза до 450),
        // поэтому проверяем на длинном отрезке.
        int changes = 0;
        int clockwise = 0;
        int counterClockwise = 0;
        int lastDir = startDir;
        int lastChangeTick = 0;
        for (int t = 0; t < 4000; ++t) {
            br::stepSim(sim, content);
            for (const br::UnitState& u : sim.units) {
                if (u.id != uid) continue;
                if (u.direction != lastDir) {
                    ++changes;
                    const int step = (u.direction - lastDir + 8) % 8;
                    if (step == 1) ++clockwise;
                    if (step == 7) ++counterClockwise;
                    std::printf("  тик %d (+%d): направление %d -> %d (%s)\n", t,
                                t - lastChangeTick, lastDir, u.direction,
                                step == 1 ? "по часовой" : "против");
                    lastChangeTick = t;
                    lastDir = u.direction;
                }
            }
        }

        int endX = 0;
        int endY = 0;
        for (const br::UnitState& u : sim.units)
            if (u.id == uid) {
                endX = u.x;
                endY = u.y;
            }

        std::printf("оглядывание: смен %d (по часовой %d, против %d), "
                    "с места не сдвинулся: %s\n",
                    changes, clockwise, counterClockwise,
                    (endX == startX && endY == startY) ? "да" : "нет");
        // Оглядывание случайно (шаг 40..70 тиков, пауза до 450); для этого
        // сида проверено, что за 4000 тиков есть повороты в обе стороны.
        // Если тест упадёт — проверить параметры updateIdle (core/sim.cpp).
        const bool ok = changes >= 2 && clockwise > 0 &&
                        counterClockwise > 0 && endX == startX &&
                        endY == startY;
        return ok ? 0 : 1;
    
}

int run_tech(br::Content& content, std::uint32_t simSeed) {

        // Дерево исследований: ветки, цены, время и что даёт уровень.
        std::printf("дерево исследований:\n");
        for (const br::Research& r : content.tech.research) {
            std::printf("  %s (%s, тип здания %d): %s\n", r.name.c_str(),
                        r.building.c_str(), r.buildingType, r.effect.c_str());
            for (const br::TechStep& l : r.levels)
                std::printf("    ур%d: %d монет, %d тиков, воин %d, конник %d, "
                            "защита %d, стрела %d, скорость %d\n",
                            l.level, l.cost, l.time, l.warriorForce,
                            l.horsemanForce, l.defense, l.shotDamage, l.speed);
        }

        // Бонусы в бою: сила удара мечника и защита по уровням.
        br::SimState s2 = br::initSim(content, simSeed);
        int fails = 0;
        auto check = [&](const char* what, int got, int want) {
            const bool ok = (got == want);
            std::printf("  %-46s %d (ожидалось %d) %s\n", what, got, want,
                        ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        int mechId = -1;
        for (const br::UnitState& u : s2.units)
            if (u.alive && u.owner == 0) { mechId = u.id; break; }
        if (mechId >= 0) {
            for (br::UnitState& u : s2.units)
                if (u.id == mechId) u.type = 4;   // мечник

            // Сила мечника по уровням клинка — из оригинальной таблицы
            // (см. rules.json, ветка blade). Имена констант — по уровням.
            constexpr int kBladeForce[3] = {3, 4, 5};
            constexpr int kShieldDefense[3] = {0, 1, 2};
            s2.research[0].blade = 0;
            check("клинок 0: сила мечника",
                  br::effectiveForce(s2, content, *FindUnit(s2, mechId)),
                  kBladeForce[0]);
            s2.research[0].blade = 1;
            check("клинок 1: сила мечника",
                  br::effectiveForce(s2, content, *FindUnit(s2, mechId)),
                  kBladeForce[1]);
            s2.research[0].blade = 2;
            check("клинок 2: сила мечника",
                  br::effectiveForce(s2, content, *FindUnit(s2, mechId)),
                  kBladeForce[2]);

            s2.research[0].shield = 0;
            check("щиты 0: защита мечника",
                  br::effectiveDefense(s2, content, *FindUnit(s2, mechId)),
                  kShieldDefense[0]);
            s2.research[0].shield = 2;
            check("щиты 2: защита мечника",
                  br::effectiveDefense(s2, content, *FindUnit(s2, mechId)),
                  kShieldDefense[2]);

            // Кони: у всадника скорость растёт с уровнем исследования.
            for (br::UnitState& u : s2.units)
                if (u.id == mechId) u.type = 8;   // всадник
            s2.research[0].horse = 0;
            const int speed0 = br::effectiveSpeed(s2, content, *FindUnit(s2, mechId));
            s2.research[0].horse = 3;
            const int speed3 = br::effectiveSpeed(s2, content, *FindUnit(s2, mechId));
            std::printf("  %-46s %d -> %d %s\n", "кони 0 -> 3: скорость всадника",
                        speed0, speed3, speed3 > speed0 ? "ок" : "ОШИБКА");
            if (!(speed3 > speed0)) ++fails;

            // Грюнвер: база 3/2, технология не должна разгонять выше 4.
            // Константы — из оригинальной таблицы (rules.json, ветка horse,
            // сторона кунгов: research[1]).
            constexpr int kGrunSpeed[3] = {3, 3, 4};      // straight
            constexpr int kGrunDiagSpeed[3] = {2, 3, 4};  // diagonal
            br::UnitState grun{};
            grun.type = 17;
            grun.owner = 1;
            const int levels[3] = {0, 2, 3};
            bool grunOk = true;
            std::printf("  %-46s", "грюнвер: скорость 0/2/3 уровня");
            for (int k = 0; k < 3; ++k) {
                s2.research[1].horse = levels[k];
                const int straight = br::effectiveSpeed(s2, content, grun);
                const int diag = br::effectiveDiagSpeed(s2, content, grun);
                std::printf(" %d/%d", straight, diag);
                if (straight != kGrunSpeed[k] || diag != kGrunDiagSpeed[k])
                    grunOk = false;
            }
            std::printf(" %s\n", grunOk ? "ок" : "ОШИБКА");
            if (!grunOk) ++fails;
        }

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_approach(br::Content& content, std::uint32_t simSeed) {
    br::MapData& map = content.map;

        // Приказ в непроходимую клетку: юнит должен подойти к ней.
        br::SimState s3 = br::initSim(content, simSeed);
        int uid = -1;
        for (const br::UnitState& u : s3.units) {
            if (!u.alive || u.owner != 0) continue;
            // Рабочий может убежать от встреченного врага и не дойти до
            // цели; для проверки подхода берём боевого юнита.
            const br::UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") continue;
            uid = u.id;
            break;
        }
        if (uid < 0) {
            std::printf("подход: нет своего юнита\n");
            return 1;
        }

        // Ищем непроходимую клетку, рядом с которой есть проходимые:
        // угол карты не подходит, к нему не подойти.
        int bx = -1;
        int by = -1;
        for (int y = 1; y < map.height - 1 && by < 0; ++y) {
            for (int x = 1; x < map.width - 1; ++x) {
                if (s3.grid.free(x, y)) continue;
                bool hasFree = false;
                for (int d = 0; d < 8 && !hasFree; ++d)
                    if (s3.grid.free(x + br::dirDx(d), y + br::dirDy(d)))
                        hasFree = true;
                if (!hasFree) continue;
                bx = x;
                by = y;
                break;
            }
        }
        if (bx < 0) {
            std::printf("подход: нет непроходимых клеток\n");
            return 1;
        }

        std::printf("подход: юнит %d к непроходимой (%d,%d)\n", uid, bx, by);
        const bool ordered = br::orderMove(s3, uid, bx, by);
        std::printf("  приказ принят: %s\n", ordered ? "да" : "нет");
        if (!ordered) return 1;

        for (int t = 0; t < 800; ++t) br::stepSim(s3, content);

        int ux = 0;
        int uy = 0;
        for (const br::UnitState& u : s3.units)
            if (u.id == uid) { ux = u.x / br::kCellUnits; uy = u.y / br::kCellUnits; }

        const int dist = std::abs(ux - bx) > std::abs(uy - by)
                             ? std::abs(ux - bx) : std::abs(uy - by);
        std::printf("  юнит остановился в (%d,%d), до цели %d клеток\n", ux, uy, dist);

        const bool inside = (ux == bx && uy == by);
        const bool nearby = dist >= 1 && dist <= 6;
        std::printf("  в непроходимой клетке: %s, рядом: %s\n",
                    inside ? "да" : "нет", nearby ? "да" : "нет");
        return (!inside && nearby) ? 0 : 1;
    
}

int run_triggers(br::Content& content, std::uint32_t simSeed) {
    br::MapData& map = content.map;

        // Зоны и триггеры: собираем сцену в памяти и проверяем три условия.
        br::SimState s5 = br::initSim(content, simSeed);
        if (s5.units.empty()) {
            std::printf("триггеры: нет юнитов\n");
            return 1;
        }

        // Зона ставится на свободную клетку вдали от юнитов: если поставить
        // её на клетку самого юнита, условие сработает сразу на нулевом тике.
        const br::UnitState& hero = s5.units[s5.units.size() > 1 ? 1 : 0];
        int zx = 2;
        int zy = 2;
        for (int cy = 1; cy < map.height - 1; ++cy) {
            bool busy = false;
            for (const br::UnitState& u : s5.units)
                if (u.alive && u.y / br::kCellUnits == cy) busy = true;
            if (busy) continue;
            zx = 2;
            zy = cy;
            break;
        }
        br::Zone zone;
        zone.id = 1;
        zone.name = "проверка";
        zone.x = zx;
        zone.y = zy;
        zone.w = 1;
        zone.h = 1;
        s5.zones.clear();
        s5.zones.push_back(zone);

        s5.triggers.clear();
        br::Trigger byTime;
        byTime.id = 1;
        byTime.name = "время 50";
        byTime.when = br::TriggerWhen::Time;
        byTime.ticks = 50;
        byTime.then = br::TriggerThen::Message;
        byTime.text = "прошло 50 тиков";
        s5.triggers.push_back(byTime);

        br::Trigger byZone;
        byZone.id = 2;
        byZone.name = "герой в зоне";
        byZone.when = br::TriggerWhen::UnitsInZone;
        byZone.zone = 1;
        byZone.side = hero.owner;
        byZone.count = 1;
        byZone.then = br::TriggerThen::Win;
        s5.triggers.push_back(byZone);

        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-44s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        // Тик 0..40: ни один триггер не должен сработать.
        for (int t = 0; t < 40; ++t) br::stepSim(s5, content);
        check("до 50 тиков время не сработало", !s5.triggers[0].fired);
        check("зона без юнитов молчит", !s5.triggers[1].fired);
        check("исход не выставлен", s5.outcome == br::MissionOutcome::None);

        // На 50-м тике срабатывает условие по времени. События живут один
        // тик (очищаются в начале шага), поэтому ловим текст внутри цикла.
        bool sawMessage = false;
        for (int t = 0; t < 20; ++t) {
            br::stepSim(s5, content);
            for (const std::string& e : s5.events)
                if (e == "прошло 50 тиков") sawMessage = true;
        }
        check("время сработало", s5.triggers[0].fired);
        check("сообщение попало в события", sawMessage);

        // Ставим юнита в зону — должен сработать триггер победы.
        for (br::UnitState& u : s5.units) {
            if (u.id != hero.id) continue;
            u.x = zone.x * br::kCellUnits + br::kCellUnits / 2;
            u.y = zone.y * br::kCellUnits + br::kCellUnits / 2;
        }
        br::stepSim(s5, content);
        check("зона сработала", s5.triggers[1].fired);
        check("миссия выполнена", s5.outcome == br::MissionOutcome::Win);

        // Повторное срабатывание невозможно: триггер помечен.
        const int firedBefore = s5.triggers[1].fired ? 1 : 0;
        for (int t = 0; t < 10; ++t) br::stepSim(s5, content);
        check("триггер не срабатывает дважды",
              firedBefore == 1 && s5.triggers[1].fired);

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_groups(br::Content& content, std::uint32_t simSeed) {

        // Группы: запоминание, выбор, чистка погибших.
        br::SimState s6 = br::initSim(content, simSeed);
        std::vector<int> mine;
        for (const br::UnitState& u : s6.units)
            if (u.alive && u.owner == 0) mine.push_back(u.id);
        if (mine.size() < 2) {
            std::printf("группы: мало своих юнитов\n");
            return 1;
        }

        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        AppState app;
        std::vector<int> two{mine[0], mine[1]};
        const int assigned = assignGroup(app, 0, s6, two);
        std::printf("  группа 1: записано %d\n", assigned);
        check("в группу записано два юнита", assigned == 2);

        app.selection.clear();
        app.selection = selectGroup(app, 0, s6);
        check("группа вернула двух юнитов", app.selection.size() == 2);
        check("номер группы у выделения", groupOfSelection(app) == 0);

        // Пустая группа остаётся пустой и не ломает выбор.
        app.selection.clear();
        app.selection = selectGroup(app, 4, s6);
        check("пустая группа ничего не выбирает", app.selection.empty());
        check("номер группы не определён", groupOfSelection(app) < 0);

        // Если один из юнитов погиб, группа отдаёт только живого.
        for (br::UnitState& u : s6.units)
            if (u.id == mine[1]) {
                u.alive = false;
                u.action = br::UnitAction::Dead;
            }
        app.selection.clear();
        app.selection = selectGroup(app, 0, s6);
        check("погибший выпал из группы", app.selection.size() == 1);
        check("в группе остался живой", app.selection.size() == 1 && app.selection[0] == mine[0]);

        // Лимит контрольной группы: не больше kMaxSquadSize (48) юнитов.
        for (int i = 0; i < br::kMaxSquadSize + 2; ++i) {
            br::UnitState u;
            u.id = s6.nextUnitId++;
            u.type = 0;
            u.owner = 0;
            u.x = (1 + i % 10) * br::kCellUnits + br::kCellUnits / 2;
            u.y = (1 + i / 10) * br::kCellUnits + br::kCellUnits / 2;
            u.hp = 50;
            u.alive = true;
            s6.units.push_back(u);
        }
        std::vector<int> big;
        for (int i = int(s6.units.size()) - (br::kMaxSquadSize + 2);
             i < int(s6.units.size()); ++i)
            big.push_back(s6.units[std::size_t(i)].id);
        check("набор для проверки лимита больше 48",
              big.size() > std::size_t(br::kMaxSquadSize));

        AppState limitApp;
        const int bigAssigned = assignGroup(limitApp, 1, s6, big);
        check("в группу записывается не больше 48",
              bigAssigned == br::kMaxSquadSize);
        limitApp.groups[2] = big;
        const std::vector<int> bigSelected =
            selectGroup(limitApp, 2, s6);
        check("группа возвращает не больше 48",
              bigSelected.size() == std::size_t(br::kMaxSquadSize));

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

namespace {

// Общее состояние run_economy: чтобы не дублировать сигнатуру в каждой
// подпроверке и явно видеть, что каждая из них читает и мутирует.
//
// Почему struct: сценарии зависят от порядка (wood-cycle → mine-click →
// move-preserves-gold → stop → mine-cycle → pose → stop-inside). Вынос
// в один контекст делает эти зависимости видимыми.
struct EconomyCtx {
    br::SimState& sim;
    br::Content& content;
    int workerId = -1;
    int woodBefore = 0;
    int moneyBefore = 0;
    int forestX = -1;
    int forestY = -1;
    int mineX = -1;
    int mineY = -1;
    int fails = 0;

    EconomyCtx(br::SimState& s, br::Content& c) : sim(s), content(c) {}

    void check(const char* what, bool ok) {
        std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    }
};

// Добыча леса + клик по конкретной клетке леса.
// Заполняет ctx.forestX/Y (нужно сценариям с orderHarvestAt).
void check_wood_cycle(EconomyCtx& ctx) {
    if (ctx.workerId < 0) return;
    ctx.check("приказ рубить лес принят",
              br::orderHarvest(ctx.sim, ctx.content, ctx.workerId, false));
    int chopSeen = 0;
    for (int t = 0; t < 20000; ++t) {
        br::stepSim(ctx.sim, ctx.content);
        for (const br::UnitState& u : ctx.sim.units)
            if (u.id == ctx.workerId && u.carryAmount > 0)
                chopSeen = u.carryAmount;
        if (ctx.sim.pools[0].amount(0, 1) > ctx.woodBefore) break;
    }
    std::printf("  лес: было %d, стало %d, в руках было %d\n", ctx.woodBefore,
                ctx.sim.pools[0].amount(0, 1), chopSeen);
    ctx.check("рабочий брал груз в руки", chopSeen > 0);
    ctx.check("лес доставлен", ctx.sim.pools[0].amount(0, 1) > ctx.woodBefore);

    // Клик по клетке леса: приказ ставит источник именно туда
    // (то же, что делает ПКМ по дереву в игре).
    for (int yy = 0; yy < int(ctx.content.map.height) && ctx.forestX < 0; ++yy)
        for (int xx = 0; xx < int(ctx.content.map.width) && ctx.forestX < 0;
             ++xx) {
            const int v = int(ctx.content.map.tile(std::uint16_t(xx),
                                                   std::uint16_t(yy)));
            if (v >= 61 && v <= 63) {
                ctx.forestX = xx;
                ctx.forestY = yy;
            }
        }
    if (ctx.forestX < 0) return;
    const bool okAt = br::orderHarvestAt(ctx.sim, ctx.content, ctx.workerId,
                                         ctx.forestX, ctx.forestY, false);
    bool onCell = false;
    for (const br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId && u.harvestX == ctx.forestX &&
            u.harvestY == ctx.forestY)
            onCell = true;
    ctx.check("клик по лесу даёт добычу этой клетки", okAt && onCell);
}

// Клик по шахте и её кайме. Заполняет ctx.mineX/Y.
//
// Если на карте нет шахты (нет тайла 78) — просто выходим. Это не
// «пропустить проверку»: без шахты нет и клика по шахте, а сценарий
// mining-cycle запустится отдельно и корректно провалится (orderHarvest
// вернёт false, mineStock не изменится).
void check_mine_click(EconomyCtx& ctx) {
    if (ctx.workerId < 0) return;
    for (int yy = 0; yy < int(ctx.content.map.height) && ctx.mineX < 0; ++yy)
        for (int xx = 0; xx < int(ctx.content.map.width) && ctx.mineX < 0;
             ++xx)
            if (int(ctx.content.map.tile(std::uint16_t(xx),
                                         std::uint16_t(yy))) == 78) {
                ctx.mineX = xx;
                ctx.mineY = yy;
            }
    if (ctx.mineX < 0) return;

    const bool okAt = br::orderHarvestAt(ctx.sim, ctx.content, ctx.workerId,
                                         ctx.mineX, ctx.mineY, true);
    bool onCell = false;
    for (const br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId && u.harvestX == ctx.mineX &&
            u.harvestY == ctx.mineY)
            onCell = true;
    ctx.check("клик по шахте даёт добычу этой клетки", okAt && onCell);

    // Кайма рудника: клик по клетке 120..127 с центром 78 должен
    // приводить к добыче из центра, а не из каймы.
    int rimX = -1;
    int rimY = -1;
    for (int yy = 0; yy < int(ctx.content.map.height) && rimX < 0; ++yy)
        for (int xx = 0; xx < int(ctx.content.map.width) && rimX < 0; ++xx) {
            const int v = int(ctx.content.map.tile(std::uint16_t(xx),
                                                   std::uint16_t(yy)));
            if (v < 120 || v > 127) continue;
            int ccx = 0;
            int ccy = 0;
            if (!br::buildingCenterAt(ctx.content.map, xx, yy, &ccx, &ccy))
                continue;
            if (int(ctx.content.map.tile(std::uint16_t(ccx),
                                         std::uint16_t(ccy))) != 78)
                continue;
            rimX = xx;
            rimY = yy;
        }
    if (rimX < 0) return;
    const bool okRim = br::orderHarvestAt(ctx.sim, ctx.content, ctx.workerId,
                                          rimX, rimY, true);
    bool atCenter = false;
    for (const br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId && u.harvestMine && u.harvestX != rimX)
            atCenter = true;
    std::printf("  кайма рудника (%d,%d): приказ %s\n", rimX, rimY,
                okRim && atCenter ? "на центр" : "не принят");
    ctx.check("клик по кайме рудника даёт добычу", okRim && atCenter);
}

// Приказ движения останавливает цикл добычи, но сохраняет груз в руках;
// dropCargo сбрасывает груз.
void check_move_preserves_gold(EconomyCtx& ctx) {
    if (ctx.workerId < 0) return;
    // orderHarvestAt с (-1,-1) — no-op: используется только чтобы сбросить
    // предыдущий приказ рубки перед ручной установкой груза; если клетка
    // леса не найдена, состояние не меняется.
    br::orderHarvestAt(ctx.sim, ctx.content, ctx.workerId, ctx.forestX,
                       ctx.forestY, false);
    if (br::UnitState* wu = ctx.sim.findUnit(ctx.workerId)) {
        wu->type = 2;
        wu->baseType = 0;
        wu->carryKind = ctx.content.resources.moneyIndex;
        wu->carryAmount = 100;
    }
    br::orderMove(ctx.sim, ctx.workerId, 30, 30);
    const br::UnitState* afterMove = ctx.sim.findUnit(ctx.workerId);
    ctx.check("приказ идти снимает цикл добычи, но сохраняет золото",
              afterMove && afterMove->harvestX < 0 &&
                  afterMove->carryAmount == 100 && afterMove->type == 2);

    br::dropCargo(ctx.sim, ctx.workerId);
    ctx.check("dropCargo сбрасывает груз",
              afterMove && afterMove->carryAmount == 0 &&
                  afterMove->type == 0);
}

// Стоп снимает все приказы.
void check_stop_clears_orders(EconomyCtx& ctx) {
    if (ctx.workerId < 0) return;
    br::orderHarvestAt(ctx.sim, ctx.content, ctx.workerId, ctx.forestX,
                       ctx.forestY, false);
    br::orderStop(ctx.sim, ctx.workerId);
    bool stopped = true;
    for (const br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId &&
            (u.harvestX >= 0 || u.targetId >= 0 || !u.path.empty() ||
             u.action != br::UnitAction::Idle))
            stopped = false;
    ctx.check("стоп снимает добычу и приказы", stopped);
}

// Полный цикл добычи золота: доходит до шахты, приносит 100 монет;
// выработанная шахта исчезает.
//
// В отличие от прежней версии — запускается всегда, а не только при
// найденной клетке тайла 78. Рабочий идёт к любой живой шахте
// (mineStock суммирует все), и на карте без шахт эта проверка
// корректно провалится на orderHarvest.
void check_mine_cycle(EconomyCtx& ctx) {
    if (ctx.workerId < 0) return;
    ctx.check("приказ работать на шахте принят",
              br::orderHarvest(ctx.sim, ctx.content, ctx.workerId, true));

    auto mineStock = [&]() {
        int sum = 0;
        for (const br::BuildingState& b : ctx.sim.buildings) {
            const br::BuildingInfo* bi = ctx.content.rules.building(b.type);
            if (bi && bi->key == "mine" && b.alive) sum += b.stock;
        }
        return sum;
    };
    auto aliveMines = [&]() {
        int n = 0;
        for (const br::BuildingState& b : ctx.sim.buildings) {
            const br::BuildingInfo* bi = ctx.content.rules.building(b.type);
            if (bi && bi->key == "mine" && b.alive) ++n;
        }
        return n;
    };

    const int stockBefore = mineStock();
    bool sawInside = false;
    int sawSack = -1;
    for (int t = 0; t < 20000; ++t) {
        br::stepSim(ctx.sim, ctx.content);
        for (const br::UnitState& u : ctx.sim.units)
            if (u.id == ctx.workerId) {
                if (u.inside) sawInside = true;
                if (u.carryKind == 0 && u.carryAmount > 0) sawSack = u.type;
            }
        if (ctx.sim.pools[0].amount(0, 0) > ctx.moneyBefore) break;
    }
    ctx.check("рабочий заходил в шахту", sawInside);
    std::printf("  рабочий с золотом: тип %d\n", sawSack);
    ctx.check("с золотом рабочий с мешком (тип 2)", sawSack == 2);
    const int stockAfter = mineStock();
    std::printf("  запас шахты: было %d, стало %d\n", stockBefore, stockAfter);
    ctx.check("запас шахты уменьшился", stockAfter < stockBefore);
    ctx.check("за ходку 100 денег",
              ctx.sim.pools[0].amount(0, 0) == ctx.moneyBefore + 100);

    // Выработанная шахта исчезает: у всех шахт остаётся по одной ходке,
    // после неё шахта «выработана» и больше не считается.
    for (br::BuildingState& b : ctx.sim.buildings) {
        const br::BuildingInfo* bi = ctx.content.rules.building(b.type);
        if (bi && bi->key == "mine" && b.alive) b.stock = 1;
    }
    const int minesBefore = aliveMines();
    br::orderHarvest(ctx.sim, ctx.content, ctx.workerId, true);
    for (int t = 0; t < 8000; ++t) br::stepSim(ctx.sim, ctx.content);
    std::printf("  шахт: было %d, стало %d\n", minesBefore, aliveMines());
    ctx.check("выработанная шахта исчезла", aliveMines() < minesBefore);
    std::printf("  деньги: было %d, стало %d\n", ctx.moneyBefore,
                ctx.sim.pools[0].amount(0, 0));
    ctx.check("деньги с шахты пришли",
              ctx.sim.pools[0].amount(0, 0) > ctx.moneyBefore);
}

// Стоп во время рубки не оставляет кадр удара.
void check_stop_clears_pose(EconomyCtx& ctx) {
    if (ctx.workerId < 0) return;
    for (br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId) {
            u.harvestX = ctx.forestX;
            u.harvestY = ctx.forestY;
            u.harvestPhase = 1;
            u.attackPhase = 1;
            u.attackTicksLeft = 5;
        }
    br::orderStop(ctx.sim, ctx.workerId);
    bool poseClean = true;
    for (const br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId && (u.attackPhase != 0 || u.harvestX >= 0))
            poseClean = false;
    ctx.check("после стопа нет кадра удара", poseClean);
}

// Стоп внутри шахты: рабочий должен оказаться снаружи.
void check_stop_inside_mine(EconomyCtx& ctx) {
    if (ctx.workerId < 0 || ctx.mineX < 0) return;
    for (br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId) {
            u.harvestX = ctx.mineX;
            u.harvestY = ctx.mineY;
            u.harvestMine = true;
            u.harvestPhase = 1;
            u.inside = true;
            u.x = ctx.mineX * br::kCellUnits + br::kCellUnits / 2;
            u.y = ctx.mineY * br::kCellUnits + br::kCellUnits / 2;
        }
    br::orderStop(ctx.sim, ctx.workerId);
    bool outside = true;
    for (const br::UnitState& u : ctx.sim.units)
        if (u.id == ctx.workerId && u.inside) outside = false;
    std::printf("  стоп внутри шахты: рабочий %s\n",
                outside ? "снаружи" : "внутри");
    ctx.check("стоп выводит рабочего из шахты", outside);
}

}  // namespace

int run_economy(br::Content& content, std::uint32_t simSeed) {
    // Добыча: рабочий сам доходит до леса/шахты, приносит ресурс.
    // Юнитов не переставляем: проверяем реальный цикл с поиском пути.
    //
    // Сценарии вынесены в подфункции (см. EconomyCtx выше). Порядок
    // важен: wood → mine-click → move-gold → stop → mine-cycle →
    // stop-pose → stop-inside. Каждая подфункция сама решает, что
    // проверять на текущей карте.
    br::SimState s7 = br::initSim(content, simSeed);
    EconomyCtx ctx(s7, content);

    ctx.woodBefore = ctx.sim.pools[0].amount(0, 1);
    ctx.moneyBefore = ctx.sim.pools[0].amount(0, 0);
    for (const br::UnitState& u : ctx.sim.units)
        if (u.alive && u.owner == 0 && content.catalog.byId(u.type) &&
            content.catalog.byId(u.type)->role == "worker")
            ctx.workerId = u.id;
    ctx.check("на карте есть рабочий", ctx.workerId >= 0);
    if (ctx.workerId < 0) {
        std::printf("итог: есть ошибки\n");
        return 1;
    }

    check_wood_cycle(ctx);
    check_mine_click(ctx);
    check_move_preserves_gold(ctx);
    check_stop_clears_orders(ctx);
    check_mine_cycle(ctx);
    check_stop_clears_pose(ctx);
    check_stop_inside_mine(ctx);

    std::printf("итог: %s\n",
                ctx.fails ? "есть ошибки" : "все проверки прошли");
    return ctx.fails ? 1 : 0;
}

int run_keys(br::Content& content, std::uint32_t simSeed) {
    (void)content;
    (void)simSeed;

        // Раскладка: печатаем, какие клавиши привязаны к командам.
        br::KeyConfig kc = br::defaultKeys();
        std::vector<std::string> warns;
        const std::string kerr = br::loadKeys("assets/data/keys.json", kc, &warns);
        std::printf("клавиши: %s\n",
                    kerr.empty() ? "файл прочитан"
                                 : ("ошибка: " + kerr).c_str());
        auto show = [](const char* name, const br::KeyBinding& b) {
            std::string names;
            for (int sc : b.keys) {
                if (!names.empty()) names += ",";
                names += SDL_GetScancodeName(
                    static_cast<SDL_Scancode>(sc));
            }
            std::printf("  %-14s %s\n", name, names.c_str());
        };
        show("камера вверх", kc.camUp);
        show("камера вниз", kc.camDown);
        show("камера влево", kc.camLeft);
        show("камера вправо", kc.camRight);
        show("стоп", kc.stop);
        show("лес", kc.harvestWood);
        show("шахта", kc.harvestMine);
        show("приблизить", kc.zoomIn);
        show("отдалить", kc.zoomOut);
        show("выход", kc.quit);
        for (const std::string& w : warns) std::printf("  замечание: %s\n", w.c_str());

        // Проверки: стоп не совпадает с перемещением камеры вниз.
        bool clash = false;
        for (int sc : kc.stop.keys)
            if (kc.camDown.matches(sc)) clash = true;
        std::printf("  стоп и «камера вниз» не пересекаются: %s\n",
                    clash ? "ОШИБКА" : "ок");
        return (kerr.empty() && !clash) ? 0 : 1;
    
}

int run_build(br::Content& content, std::uint32_t simSeed) {
    br::MapData& map = content.map;

        // Стройка: рабочий ставит избу на свободной площадке.
        br::SimState s8 = br::initSim(content, simSeed);
        int workerId = -1;
        for (const br::UnitState& u : s8.units)
            if (u.alive && u.owner == 0 && content.catalog.byId(u.type) &&
                content.catalog.byId(u.type)->role == "worker")
                workerId = u.id;
        int hutId = -1;
        for (const br::BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "hut") hutId = bi.id;
        if (workerId < 0 || hutId < 0) {
            std::printf("стройка: нет рабочего или избы\n");
            return 1;
        }

        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        // Денег и леса заведомо хватает.
        s8.pools[0].add(0, 0, 5000);
        s8.pools[0].add(0, 1, 5000);

        // Свободная площадка 2x2 недалеко от рабочего.
        const br::UnitState* w = nullptr;
        for (const br::UnitState& u : s8.units)
            if (u.id == workerId) w = &u;
        int cx = -1;
        int cy = -1;
        for (int r = 2; r < 12 && cx < 0; ++r)
            for (int dy = -r; dy <= r && cx < 0; ++dy)
                for (int dx = -r; dx <= r && cx < 0; ++dx) {
                    const int x = w->x / br::kCellUnits + dx;
                    const int y = w->y / br::kCellUnits + dy;
                    bool okArea = true;
                    for (int oy = -1; oy <= 0 && okArea; ++oy)
                        for (int ox = -1; ox <= 0 && okArea; ++ox)
                            if (!s8.grid.free(x + ox, y + oy)) okArea = false;
                    if (!okArea) continue;
                    cx = x;
                    cy = y;
                }
        std::printf("  площадка (%d,%d)\n", cx, cy);

        // mayBLT: под площадкой должен быть грунт, а в периметре — своя дорога.
        for (int oy = -1; oy <= 0; ++oy)
            for (int ox = -1; ox <= 0; ++ox)
                if (cx + ox >= 0 && cy + oy >= 0 &&
                    cx + ox < map.width && cy + oy < map.height)
                    map.tiles[std::size_t(cy + oy) * map.width +
                              std::size_t(cx + ox)] = 1;
        if (cx + 1 < map.width && cy >= 0 && cy < map.height)
            map.tiles[std::size_t(cy) * map.width + std::size_t(cx + 1)] = 7;

        const int moneyBefore = s8.pools[0].amount(0, 0);
        const int woodBefore = s8.pools[0].amount(0, 1);
        const bool ordered = br::orderBuild(s8, content, workerId, hutId, cx, cy);
        check("приказ строить принят", ordered);
        check("деньги списаны", s8.pools[0].amount(0, 0) < moneyBefore);
        check("лес списан", s8.pools[0].amount(0, 1) < woodBefore);

        const std::size_t before = s8.buildings.size();
        int midTile = -1;
        for (int t = 0; t < 4000; ++t) {
            br::stepSim(s8, content);
            if (s8.newBuildings.size() == 2 && midTile < 0) {
                br::MapData snap = map;
                br::SimState tmp = s8;
                br::Content tmpContent = content;
                tmpContent.map = snap;
                br::applyNewBuildings(tmp, tmpContent);
                midTile = tmpContent.map.tile(std::uint16_t(cx),
                                              std::uint16_t(cy));
            }
        }
        std::printf("  зданий: было %zu, стало %zu, новых записей %zu\n", before,
                    s8.buildings.size(), s8.newBuildings.size());
        check("здание появилось", s8.buildings.size() == before + 1);
        check("запись для карты создана", !s8.newBuildings.empty());
        check("последняя запись — готовая",
              !s8.newBuildings.empty() && s8.newBuildings.back().stage < 0);
        check("стадии стройки были (материалы + каркас)",
              s8.newBuildings.size() == 3 &&
                  s8.newBuildings[0].stage == 0 &&
                  s8.newBuildings[1].stage == 1 &&
                  midTile == 109);
        bool tileWritten = false;
        if (!s8.newBuildings.empty()) {
            const br::NewBuilding& nb = s8.newBuildings.back();
            const br::BuildingInfo* bi = content.rules.building(nb.type);
            if (bi) {
                br::MapData copy = map;
                br::placeBuildingTiles(copy, bi->tile, nb.size, nb.cx, nb.cy);
                tileWritten = (copy.tile(std::uint16_t(nb.cx),
                                         std::uint16_t(nb.cy))) ==
                              (bi->tile);
            }
        }
        check("тайл здания записывается в карту", tileWritten);

        // Предпросмотр: свободная площадка — можно, занятая — нельзя.
        // Где-то рядом есть хотя бы одна свободная площадка.
        int allowed = 0;
        for (int dy = -10; dy <= 10; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                if (br::canPlaceBuilding(s8, content, hutId, cx + dx, cy + dy))
                    ++allowed;
        std::printf("  свободных площадок рядом: %d\n", allowed);
        check("свободные площадки находятся", allowed > 0);
        const int bx0 = s8.buildings.back().cx;
        const int by0 = s8.buildings.back().cy;
        check("занятая площадка запрещена",
              !br::canPlaceBuilding(s8, content, hutId, bx0, by0));

        // 3. Крестьянин с брёвнами строит здание -> снимает груз на стройке ->
        //    после постройки поднимает брёвна, сдаёт в здание и возвращается к лесу.
        {
            br::SimState s9 = br::initSim(content, simSeed);
            s9.pools[0].add(0, content.resources.moneyIndex, 5000);
            s9.pools[0].add(0, content.resources.woodIndex, 5000);
            int workerWithLogs = -1;
            for (const br::UnitState& u : s9.units)
                if (u.alive && u.owner == 0 && content.catalog.byId(u.type) &&
                    content.catalog.byId(u.type)->role == "worker")
                    workerWithLogs = u.id;
            check("есть рабочий для стройки с грузом", workerWithLogs >= 0);

            int bx = -1;
            int by = -1;
            for (int y = 4; y < s9.grid.height - 4 && bx < 0; ++y)
                for (int x = 4; x < s9.grid.width - 4 && bx < 0; ++x)
                    if (br::canPlaceBuilding(s9, content, hutId, x, y, 0)) {
                        bx = x;
                        by = y;
                    }
            check("найдена площадка с дорогой", bx >= 0);

            br::UnitState* wu = s9.findUnit(workerWithLogs);
            if (wu && bx >= 0) {
                // Даём крестьянину брёвна и активный район рубки.
                wu->baseType = wu->type;
                wu->type = 1;
                wu->carryKind = content.resources.woodIndex;
                wu->carryAmount = content.resources.woodPerTrip;
                wu->harvestMine = false;
                wu->harvestPhase = 2;
                wu->harvestX = -1;
                wu->harvestY = -1;
                wu->harvestOriginX = wu->x / br::kCellUnits;
                wu->harvestOriginY = wu->y / br::kCellUnits;

                const bool okBuild =
                    br::orderBuild(s9, content, workerWithLogs, hutId, bx, by);
                check("orderBuild с брёвнами принят", okBuild);
                check("в пути к стройке крестьянин ещё с брёвнами",
                      wu->type == 1 && wu->stashedCarryType == 1);

                bool lostLogsWhileBuilding = false;
                bool pickedLogsAfterBuild = false;
                bool returnedToForest = false;
                int woodAfterBuild = -1;
                int woodAfterDrop = -1;

                for (int t = 0; t < 6000; ++t) {
                    br::stepSim(s9, content);
                    const br::UnitState* u = s9.findUnit(workerWithLogs);
                    if (!u) break;
                    if (u->action == br::UnitAction::Build && u->type == 0)
                        lostLogsWhileBuilding = true;
                    if (u->buildType < 0 && u->harvestPhase == 2 &&
                        u->type == 1 && !pickedLogsAfterBuild) {
                        pickedLogsAfterBuild = true;
                        woodAfterBuild = s9.pools[0].amount(
                            0, content.resources.woodIndex);
                    }
                    if (pickedLogsAfterBuild && u->harvestPhase == 0 &&
                        u->type == 0 && u->harvestX >= 0) {
                        returnedToForest = true;
                        woodAfterDrop = s9.pools[0].amount(
                            0, content.resources.woodIndex);
                        break;
                    }
                }
                check("на стройке брёвна сняты (анимация работы)",
                      lostLogsWhileBuilding);
                check("после стройки брёвна подняты", pickedLogsAfterBuild);
                check("брёвна сданы в здание (лес вырос)",
                      woodAfterDrop > woodAfterBuild);
                check("рабочий вернулся рубить лес", returnedToForest);
            }
        }

        // 4. Встречный кунг ИИ не проходит сквозь отряд и вступает в бой,
        //    а юнит игрока при ручном приказе движения не отвлекается на врага.
        {
            br::SimState s10 = br::initSim(content, simSeed);
            s10.units.clear();

            br::UnitState human;
            human.id = 1;
            human.type = 4;   // мечник игрока
            human.owner = 0;
            human.x = 10 * br::kCellUnits + br::kCellUnits / 2;
            human.y = 10 * br::kCellUnits + br::kCellUnits / 2;
            human.hp = 100;
            human.alive = true;

            br::UnitState kung;
            kung.id = 2;
            kung.type = 13;   // кунг-воин ИИ
            kung.owner = 1;
            kung.x = 14 * br::kCellUnits + br::kCellUnits / 2;
            kung.y = 10 * br::kCellUnits + br::kCellUnits / 2;
            kung.hp = 100;
            kung.alive = true;

            s10.units.push_back(human);
            s10.units.push_back(kung);
            s10.rebuildOccupancy();

            // Отправляем обоих навстречу друг другу без приказа атаки.
            br::orderMove(s10, 1, 16, 10);
            br::orderMove(s10, 2, 8, 10);

            bool humanMovedWithoutAutoAttack = false;
            for (int t = 0; t < 120; ++t) {
                br::stepSim(s10, content);
                const br::UnitState* h = s10.findUnit(1);
                if (h && h->action == br::UnitAction::Move && h->targetId < 0)
                    humanMovedWithoutAutoAttack = true;
            }

            const br::UnitState* hAfter = s10.findUnit(1);
            const br::UnitState* kAfter = s10.findUnit(2);
            check("юниты не прошли сквозь друг друга",
                  hAfter && kAfter &&
                      (hAfter->x / br::kCellUnits != kAfter->x / br::kCellUnits ||
                       hAfter->y / br::kCellUnits != kAfter->y / br::kCellUnits));
            check("встречный кунг ИИ вступил в бой",
                  kAfter && (kAfter->targetId == 1 || kAfter->hp < 100));
            check("боец игрока при orderMove не срывается в автоатаку на ходу",
                  humanMovedWithoutAutoAttack);

            // Проверяем ручной отвод мечника игрока назад на свободной клетке:
            // он должен выполнить orderMove, не переключаясь в автоатаку.
            int retreatStartX = -1;
            if (hAfter) {
                if (br::UnitState* kEdit = s10.findUnit(2)) kEdit->alive = false;
                int sx = -1;
                int sy = -1;
                for (int y = 5; y < s10.grid.height - 5 && sx < 0; ++y)
                    for (int x = 6; x < s10.grid.width - 5 && sx < 0; ++x)
                        if (s10.grid.free(x, y) && s10.grid.free(x - 1, y)) {
                            sx = x;
                            sy = y;
                        }
                if (sx >= 0) {
                    retreatStartX = sx;
                    br::UnitState* hEdit = s10.findUnit(1);
                    if (hEdit) {
                        hEdit->x = sx * br::kCellUnits + br::kCellUnits / 2;
                        hEdit->y = sy * br::kCellUnits + br::kCellUnits / 2;
                    }
                    s10.rebuildOccupancy();
                    br::orderMove(s10, 1, sx - 1, sy);
                    for (int t = 0; t < 80; ++t) br::stepSim(s10, content);
                    hAfter = s10.findUnit(1);
                }
            }
            check("мечник игрока выполнил отход по orderMove",
                  hAfter && retreatStartX >= 0 &&
                      (hAfter->x / br::kCellUnits) < retreatStartX);
        }

        // 5. Двое строителей работают над одной площадкой и не создают
        //    второе здание; после завершения оба прекращают стройку.
        {
            br::SimState s11 = br::initSim(content, simSeed);
            s11.pools[0].add(0, content.resources.moneyIndex, 10000);
            s11.pools[0].add(0, content.resources.woodIndex, 10000);
            std::vector<int> builders;
            for (const br::UnitState& u : s11.units) {
                if (!u.alive || u.owner != 0) continue;
                const br::UnitSprite* sp = content.catalog.byId(u.type);
                if (sp && sp->role == "worker") builders.push_back(u.id);
                if (builders.size() >= 2) break;
            }
            check("найдены двое строителей", builders.size() == 2);

            int jx = -1;
            int jy = -1;
            for (int y = 4; y < s11.grid.height - 4 && jx < 0; ++y)
                for (int x = 4; x < s11.grid.width - 4 && jx < 0; ++x)
                    if (br::canPlaceBuilding(s11, content, hutId, x, y, 0)) {
                        jx = x;
                        jy = y;
                    }
            check("найдена площадка для совместной стройки", jx >= 0);

            if (builders.size() == 2 && jx >= 0) {
                const std::size_t buildingsBefore = s11.buildings.size();
                bool orderedBoth = true;
                for (int id : builders)
                    orderedBoth = orderedBoth &&
                                  br::orderBuild(s11, content, id, hutId, jx, jy);
                check("оба приказа стройки приняты", orderedBoth);
                const br::UnitState* b0 = s11.findUnit(builders[0]);
                const br::UnitState* b1 = s11.findUnit(builders[1]);
                check("оба строителя сразу пошли к площадке",
                      b0 && b1 && !b0->path.empty() && !b1->path.empty());

                bool built = false;
                for (int t = 0; t < 6000; ++t) {
                    br::stepSim(s11, content);
                    for (const br::BuildingState& b : s11.buildings)
                        if (b.alive && b.type == hutId && b.cx == jx &&
                            b.cy == jy && b.buildProgress == 0) {
                            built = true;
                            break;
                        }
                    if (built) break;
                }
                // Даём второму строителю тик на выход из стройки.
                if (built)
                    for (int t = 0; t < 5; ++t) br::stepSim(s11, content);
                int sameSite = 0;
                for (const br::BuildingState& b : s11.buildings)
                    if (b.alive && b.type == hutId && b.cx == jx && b.cy == jy)
                        ++sameSite;
                check("совместная стройка создала одно здание",
                      built && sameSite == 1 &&
                          s11.buildings.size() == buildingsBefore + 1);
                bool bothStopped = true;
                for (int id : builders) {
                    const br::UnitState* u = s11.findUnit(id);
                    if (!u || u->buildType >= 0 ||
                        u->action == br::UnitAction::Build)
                        bothStopped = false;
                }
                check("после стройки оба строителя остановлены", bothStopped);
            }
        }

        // 4. Осиротевшая кайма 120..127 без центра здания — чистый грунт.
        {
            br::MapData m;
            m.width = 8;
            m.height = 8;
            m.tiles.assign(8 * 8, 1);
            m.tiles[std::size_t(3) * 8 + 3] = 121;
            check("кайма без центра -> грунт 1",
                  br::resolveTile(m, 3, 3) == 1);
            m.tiles[std::size_t(0) * 8 + 0] = 120;
            check("кайма у края карты -> грунт 1",
                  br::resolveTile(m, 0, 0) == 1);
        }

        // 5. Площадка пересекает живое здание, хотя grid.blocked сброшен.
        {
            br::Content tc = content;
            br::SimState ts = br::initSim(tc, simSeed);
            const br::BuildingState* live = nullptr;
            for (const br::BuildingState& b : ts.buildings)
                if (b.alive && b.owner == 0) {
                    live = &b;
                    break;
                }
            check("есть живое здание для проверки пересечения", live != nullptr);
            if (live && workerId >= 0) {
                const int bx = live->cx;
                const int by = live->cy;
                const int span = (live->size >= 3) ? 1 : 0;
                for (int dy = -span; dy <= span; ++dy)
                    for (int dx = -span; dx <= span; ++dx) {
                        const int x = bx + dx;
                        const int y = by + dy;
                        tc.map.tiles[std::size_t(y) * tc.map.width +
                                     std::size_t(x)] = 1;
                        ts.grid.blocked[std::size_t(y) * ts.grid.width +
                                        std::size_t(x)] = 0;
                    }
                for (br::UnitState& u : ts.units)
                    if (u.alive && std::abs(u.x / br::kCellUnits - bx) <=
                                       span + 1 &&
                        std::abs(u.y / br::kCellUnits - by) <= span + 1) {
                        u.x = br::kCellUnits + br::kCellUnits / 2;
                        u.y = br::kCellUnits + br::kCellUnits / 2;
                    }
                ts.rebuildOccupancy();
                check("canPlace: пересечение со зданием запрещено",
                      !br::canPlaceBuilding(ts, tc, hutId, bx, by, -1));

                ts.pools[0].add(0, content.resources.moneyIndex, 5000);
                ts.pools[0].add(0, content.resources.woodIndex, 5000);
                std::string why;
                const bool orderedOverlap =
                    br::orderBuild(ts, tc, workerId, hutId, bx, by, &why);
                check("orderBuild: пересечение со зданием запрещено",
                      !orderedOverlap &&
                          why.find("зданием") != std::string::npos);
            }
        }

        // 6. orderRepair на недостроенное здание: далёкий рабочий сначала Move.
        {
            br::Content tc = content;
            br::SimState ts = br::initSim(tc, simSeed);
            int repairWorker = -1;
            for (const br::UnitState& u : ts.units)
                if (u.alive && u.owner == 0 && content.catalog.byId(u.type) &&
                    content.catalog.byId(u.type)->role == "worker") {
                    repairWorker = u.id;
                    break;
                }
            br::BuildingState* site = nullptr;
            for (br::BuildingState& b : ts.buildings)
                if (b.alive && b.owner == 0) {
                    site = &b;
                    break;
                }
            check("есть недострой для orderRepair", site != nullptr);
            if (site && repairWorker >= 0) {
                site->buildProgress = 50;
                for (br::UnitState& u : ts.units) {
                    if (u.id != repairWorker) {
                        u.buildId = -1;
                        u.buildType = -1;
                    }
                }
                const int cx = site->cx;
                const int cy = site->cy;
                for (int y = cy - 5; y <= cy + 5; ++y)
                    for (int x = cx - 5; x <= cx + 5; ++x) {
                        if (x < 0 || y < 0 || x >= ts.grid.width ||
                            y >= ts.grid.height)
                            continue;
                        tc.map.tiles[std::size_t(y) * tc.map.width +
                                     std::size_t(x)] = 1;
                        ts.grid.blocked[std::size_t(y) * ts.grid.width +
                                        std::size_t(x)] = 0;
                    }
                br::UnitState* w = ts.findUnit(repairWorker);
                w->x = (cx + 5) * br::kCellUnits + br::kCellUnits / 2;
                w->y = cy * br::kCellUnits + br::kCellUnits / 2;
                w->action = br::UnitAction::Idle;
                w->timer = 0;
                w->path.clear();
                ts.rebuildOccupancy();
                std::string why;
                const bool okRepair =
                    br::orderRepair(ts, tc, repairWorker, site->id, &why);
                const br::UnitState* after = ts.findUnit(repairWorker);
                check("orderRepair: далёкий рабочий сначала идёт (Move)",
                      okRepair && after &&
                          after->action == br::UnitAction::Move);
            }
        }

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_hire(br::Content& content, std::uint32_t simSeed) {

        // Найм: здание готовит юнита, тот появляется рядом.
        br::SimState s9 = br::initSim(content, simSeed);
        int bId = -1;
        for (const br::BuildingState& b : s9.buildings)
            if (b.alive && b.owner == 0 && b.buildProgress == 0) bId = b.id;
        if (bId < 0) { std::printf("найм: нет своего здания\n"); return 1; }

        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };
        // Найм платный: выдаём денег, иначе приказ отклоняется.
        const int hireMoneyBefore = s9.pools[0].amount(0, 0);
        s9.pools[0].add(0, 0, 1000);
        const std::size_t unitsBefore = s9.units.size();
        std::string why;
        check("приказ готовить крестьянина",
              br::orderProduce(s9, content, bId, 0, &why));
        int ticks = 0;
        for (; ticks < 400; ++ticks) {
            br::stepSim(s9, content);
            if (s9.units.size() > unitsBefore) break;
        }
        std::printf("  юнитов: было %zu, стало %zu, тиков %d\n", unitsBefore,
                    s9.units.size(), ticks);
        check("юнит появился", s9.units.size() == unitsBefore + 1);
        check("деньги за найм списаны",
              s9.pools[0].amount(0, 0) < hireMoneyBefore + 1000);
        bool freshOk = false;
        if (s9.units.size() > unitsBefore) {
            const br::UnitState& u = s9.units.back();
            freshOk = u.type == 0 && u.owner == 0 &&
                      u.x / br::kCellUnits >= 0 && u.y / br::kCellUnits >= 0;
        }
        check("это крестьянин своей стороны", freshOk);
        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_research(br::Content& content, std::uint32_t simSeed) {

        // Исследование: деньги списываются, уровень растёт по таймеру.
        br::SimState s10 = br::initSim(content, simSeed);
        s10.pools[0].add(0, 0, 5000);

        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        const int moneyBefore = s10.pools[0].amount(0, 0);
        const int levelBefore = br::researchLevel(s10, 0, 0);
        std::string why;
        const bool started = br::requestResearch(s10, content, 0, 0, &why);
        std::printf("  старт (лучники): %s\n", started ? "ок" : why.c_str());
        check("исследование начато", started);
        check("деньги списаны", s10.pools[0].amount(0, 0) < moneyBefore);
        check("уровень пока прежний", br::researchLevel(s10, 0, 0) == levelBefore);

        // Второй запуск той же ветки запрещён.
        std::string why2;
        check("повторный запуск запрещён",
              !br::requestResearch(s10, content, 0, 0, &why2));

        int ticks = 0;
        for (; ticks < 400; ++ticks) {
            br::stepSim(s10, content);
            if (br::researchLevel(s10, 0, 0) > levelBefore) break;
        }
        std::printf("  изучено за %d тиков, уровень %d\n", ticks,
                    br::researchLevel(s10, 0, 0));
        check("уровень вырос", br::researchLevel(s10, 0, 0) == levelBefore + 1);
        check("время из tech.json (150)", ticks + 1 == 150);

        // Нехватка денег: приказ отклоняется.
        const std::pair<int, int> spendAll[1] = {{0, s10.pools[0].amount(0, 0)}};
        s10.pools[0].spend(0, spendAll);
        std::string why3;
        check("без денег нельзя",
              !br::requestResearch(s10, content, 0, 1, &why3));

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_resources(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;

        // Самопроверка хранилища ресурсов: старт, предел, списание.
        br::ResourcePool pool(content.resources);
        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        std::printf("ресурсы: видов %d, сторон %d\n", pool.kindCount(), pool.sideCount());
        check("старт: у людей лес 150", pool.amount(0, 1) == 150);
        check("старт: у людей деньги 0", pool.amount(0, 0) == 0);

        check("добавили 100 денег", pool.add(0, 0, 100) == 100);
        check("стало 100", pool.amount(0, 0) == 100);
        // На счету уже 100, поэтому добавится 999899 до предела.
        check("предел: добавили миллион", pool.add(0, 0, 1000000) == 999899);
        check("упёрлись в 999999", pool.amount(0, 0) == 999999);

        const std::pair<int, int> c500_50[2] = {{0, 500}, {1, 50}};
        check("хватает на 500 и 50 леса",
              pool.canAfford(0, c500_50) == br::SpendResult::Ok);
        int missing = -1;
        const std::pair<int, int> c500_5000[2] = {{0, 500}, {1, 5000}};
        check("не хватает леса",
              pool.canAfford(0, c500_5000, &missing) ==
                      br::SpendResult::NotEnough && missing == 1);

        check("списали 500 денег и 50 леса",
              pool.spend(0, c500_50) == br::SpendResult::Ok);
        check("денег осталось 999499", pool.amount(0, 0) == 999499);
        check("леса осталось 100", pool.amount(0, 1) == 100);

        const int moneyBefore = pool.amount(0, 0);
        const std::pair<int, int> tooMuch[1] = {{0, 99999999}};
        check("отказ при нехватке ничего не меняет",
              pool.spend(0, tooMuch) == br::SpendResult::NotEnough &&
                      pool.amount(0, 0) == moneyBefore);

        check("у кунгов свой счёт", pool.amount(1, 0) == 0 && pool.amount(1, 1) == 150);
        check("подпись значения: 000150",
              br::ResourcePool::format(150) == "000150");

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

int run_stack(br::Content& content, std::uint32_t simSeed) {

        // Регрессия: двое своих на одной клетке должны суметь разойтись по
        // приказу строем. Раньше они блокировали друг другу точку отправления,
        // orderGroupMove возвращал 0, и отряд замирал на месте.
        br::SimState s = br::initSim(content, simSeed);
        int fails = 0;
        auto check = [&](const char* what, bool ok) {
            std::printf("  %-46s %s\n", what, ok ? "ок" : "ОШИБКА");
            if (!ok) ++fails;
        };

        std::vector<int> ids;
        for (const br::UnitState& u : s.units)
            if (u.alive && u.owner == 0 && ids.size() < 2) ids.push_back(u.id);
        if (ids.size() < 2) {
            std::printf("стопка: мало своих юнитов\n");
            return 1;
        }

        // Оригинальные клетки двух своих юнитов: обе заведомо достижимы,
        // потому что юниты на них появляются.
        int ax = 0, ay = 0, bx = 0, by = 0;
        for (const br::UnitState& u : s.units) {
            if (u.id == ids[0]) { ax = u.x / br::kCellUnits; ay = u.y / br::kCellUnits; }
            if (u.id == ids[1]) { bx = u.x / br::kCellUnits; by = u.y / br::kCellUnits; }
        }
        if (ax == bx && ay == by) {
            std::printf("стопка: юниты уже на одной клетке\n");
            return 1;
        }

        // Ставим обоих на клетку первого.
        for (int id : ids)
            for (br::UnitState& u : s.units)
                if (u.id == id) {
                    u.x = ax * br::kCellUnits + br::kCellUnits / 2;
                    u.y = ay * br::kCellUnits + br::kCellUnits / 2;
                    u.action = br::UnitAction::Idle;
                    u.harvestX = -1;
                }

        // Оба получают приказ строем к клетке второго (достижимой); строй
        // разводит их по разным клеткам, поэтому столкновения нет.
        const int given = br::orderGroupMove(s, ids, bx, by);
        std::printf("  строй: %d из 2, старт (%d,%d) -> цель (%d,%d)\n",
                    given, ax, ay, bx, by);
        check("оба приняли приказ строем", given == 2);

        for (int t = 0; t < 3000; ++t) br::stepSim(s, content);
        int onStart = 0;
        int idle = 0;
        bool stacked = false;
        std::vector<std::pair<int, int>> cells;
        for (int id : ids)
            for (const br::UnitState& u : s.units)
                if (u.id == id) {
                    const int cx = u.x / br::kCellUnits;
                    const int cy = u.y / br::kCellUnits;
                    if (cx == ax && cy == ay) ++onStart;
                    if (u.action == br::UnitAction::Idle) ++idle;
                    for (const auto& c : cells)
                        if (c.first == cx && c.second == cy) stacked = true;
                    cells.emplace_back(cx, cy);
                }
        std::printf("  на старте %d, дошли %d, наложились %s\n", onStart, idle,
                    stacked ? "да" : "нет");
        check("оба ушли со стартовой клетки", onStart == 0);
        check("оба дошли", idle == 2);
        check("не наложились в цели", !stacked);

        std::printf("итог: %s\n", fails ? "есть ошибки" : "все проверки прошли");
        return fails ? 1 : 0;
    
}

}  // namespace

// Звук: загрузить WAV из sounds.json и проиграть первый эффект.
//
// Устройства вывода может не быть — тогда проверка пропускается.
int run_sound(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SoundPlayer p;
    if (!p.init(4)) {
        std::printf("звук: нет устройства — пропуск\n");
        return 0;
    }
    const bool ok = p.load(content.sounds);
    if (ok) p.play(0);
    p.shutdown();
    std::printf("звук: %s\n", ok ? "ок" : "не загружено");
    return ok ? 0 : 1;
}

// Меню: клавиатура и мышь доходят до выбора пункта.
//
// События подкладываются в очередь SDL, поэтому проверка не требует окна.
int run_menu(br::Content& content, std::uint32_t simSeed) {
    (void)content;
    (void)simSeed;
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("меню: нет видео — пропуск\n");
        return 0;
    }
    SDL_Window* w = SDL_CreateWindow("menu-test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (!ren) {
        std::printf("меню: нет рендерера — пропуск\n");
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return 0;
    }
    int ok = 0;
    int total = 0;
    {
        br::FontAtlas font;
        if (!font.load(ren, "assets/data/wfont.png")) {
            std::printf("меню: шрифт не загружен — пропуск\n");
        } else {
            // 1. Enter выбирает первый пункт.
            SDL_Event ev{};
            ev.type = SDL_EVENT_KEY_DOWN;
            ev.key.scancode = SDL_SCANCODE_RETURN;
            SDL_PushEvent(&ev);
            ++total;
            if (br::runMenu(ren, font, "Т", "", {{"А"}}, true) == 0) ++ok;

            // 3. Пункт «Миссии» в меню (второй).
            {
                const std::vector<br::MenuItem> items = {
                    {"Новая игра"}, {"Миссии"}, {"Настройки"}, {"Выход"}};
                const std::vector<SDL_FRect> rs = br::menuRects(4);
                SDL_Event mev2{};
                mev2.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                mev2.button.button = SDL_BUTTON_LEFT;
                mev2.button.x = rs[1].x + 2.0f;
                mev2.button.y = rs[1].y + 2.0f;
                SDL_PushEvent(&mev2);
                ++total;
                if (br::runMenu(ren, font, "Т", "", items, true) == 1) ++ok;
            }

            // 4. Экран миссий: клик по первой строке.
            {
                const std::vector<br::MissionEntry> list = br::listMissions();
                if (!list.empty()) {
                    const std::vector<SDL_FRect> rs =
                        br::missionRowRects(list.size());
                    SDL_Event mev3{};
                    mev3.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    mev3.button.button = SDL_BUTTON_LEFT;
                    mev3.button.x = rs[0].x + 2.0f;
                    mev3.button.y = rs[0].y + 2.0f;
                    SDL_PushEvent(&mev3);
                    ++total;
                    if (br::runMissionSelect(ren, font, list, -1) == 0) ++ok;
                }
            }

            // 2. Клик мышью по первому пункту.
            const std::vector<SDL_FRect> rects = br::menuRects(1);
            SDL_Event mev{};
            mev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            mev.button.button = SDL_BUTTON_LEFT;
            mev.button.x = rects[0].x + 2.0f;
            mev.button.y = rects[0].y + 2.0f;
            SDL_PushEvent(&mev);
            ++total;
            if (br::runMenu(ren, font, "Т", "", {{"А"}}, true) == 0) ++ok;

            // 5. Меню паузы: сохранение, блокировка загрузки и навигация.
            {
                const std::vector<SDL_FRect> pauseRects = br::menuRects(10);
                br::PauseMenu pm;
                pm.open(false);

                SDL_Event saveClick{};
                saveClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                saveClick.button.button = SDL_BUTTON_LEFT;
                saveClick.button.x = pauseRects[2].x + 4.0f;
                saveClick.button.y = pauseRects[2].y + 4.0f;
                ++total;
                if (pm.handleEvent(saveClick) == br::PauseResult::SaveGame)
                    ++ok;

                SDL_Event behaviorClick{};
                behaviorClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                behaviorClick.button.button = SDL_BUTTON_LEFT;
                behaviorClick.button.x = pauseRects[7].x + 4.0f;
                behaviorClick.button.y = pauseRects[7].y + 4.0f;
                ++total;
                if (pm.handleEvent(behaviorClick) ==
                    br::PauseResult::PeasantSettings)
                    ++ok;

                // Возвращаем выбор на «Сохранить» для проверки навигации.
                pm.open(false);
                pm.handleEvent(saveClick);

                SDL_Event disabledLoadClick{};
                disabledLoadClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                disabledLoadClick.button.button = SDL_BUTTON_LEFT;
                disabledLoadClick.button.x = pauseRects[3].x + 4.0f;
                disabledLoadClick.button.y = pauseRects[3].y + 4.0f;
                ++total;
                if (pm.handleEvent(disabledLoadClick) ==
                    br::PauseResult::None)
                    ++ok;

                SDL_Event downKey{};
                downKey.type = SDL_EVENT_KEY_DOWN;
                downKey.key.scancode = SDL_SCANCODE_DOWN;
                pm.handleEvent(downKey);
                SDL_Event enterKey{};
                enterKey.type = SDL_EVENT_KEY_DOWN;
                enterKey.key.scancode = SDL_SCANCODE_RETURN;
                ++total;
                if (pm.handleEvent(enterKey) == br::PauseResult::Briefing)
                    ++ok;

                pm.open(true);
                SDL_Event enabledLoadClick{};
                enabledLoadClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                enabledLoadClick.button.button = SDL_BUTTON_LEFT;
                enabledLoadClick.button.x = pauseRects[3].x + 4.0f;
                enabledLoadClick.button.y = pauseRects[3].y + 4.0f;
                ++total;
                if (pm.handleEvent(enabledLoadClick) ==
                    br::PauseResult::LoadGame)
                    ++ok;

                // «Начать с начала»: подтверждение, отмена по Esc и выбор «Да».
                SDL_Event restartClick{};
                restartClick.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                restartClick.button.button = SDL_BUTTON_LEFT;
                restartClick.button.x = pauseRects[1].x + 4.0f;
                restartClick.button.y = pauseRects[1].y + 4.0f;
                pm.open(true);
                ++total;
                if (pm.handleEvent(restartClick) == br::PauseResult::None &&
                    pm.visible())
                    ++ok;

                SDL_Event escKey{};
                escKey.type = SDL_EVENT_KEY_DOWN;
                escKey.key.scancode = SDL_SCANCODE_ESCAPE;
                ++total;
                if (pm.handleEvent(escKey) == br::PauseResult::None &&
                    pm.visible())
                    ++ok;

                pm.handleEvent(restartClick);
                SDL_Event upKey{};
                upKey.type = SDL_EVENT_KEY_DOWN;
                upKey.key.scancode = SDL_SCANCODE_UP;
                pm.handleEvent(upKey);
                ++total;
                if (pm.handleEvent(enterKey) == br::PauseResult::Restart)
                    ++ok;
            }
        }
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    std::printf("меню: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Настройки: сохранение/чтение и мышь на экране (кнопка «>» и «Готово»).
int run_settings(br::Content& content, std::uint32_t simSeed) {
    (void)content;
    (void)simSeed;

    // 1. Файл: записали — прочитали то же.
    br::GameSettings a;
    a.musicVolume = 30;
    a.soundVolume = 70;
    a.gameSpeed = 200;
    a.musicMode = 2;
    a.musicTrack = 4;
    a.musicAutoNext = true;
    a.musicShuffle = true;
    a.musicLoop = false;
    a.commandKeys = {"Q", "E", "R", "T", "F", "G"};
    a.showUnitStanceBadges = false;
    a.showUnselectedStanceBadges = false;
    a.cameraKeys = {"I", "K", "J", "L", "F7", "F8"};
    a.mouseSelect = "MIDDLE";
    a.mouseOrder = "RIGHT";
    a.fullscreen = true;
    a.resolution = 4;
    a.uiScale = 125;
    a.peasantMineSearch = 2;
    a.peasantWaitTicks = 60;
    a.peasantPassWaiting = true;
    a.mageBehavior = 2;
    a.squadSpeedSync = true;
    a.squadMaxStretch = 8;
    a.siegeBehavior = 2;
    a.siegeRepositionLimit = 4;
    a.attackerLimitAutoChase = false;
    a.attackerAutoChaseLimit = 35;
    a.peasantAutoRepair = true;
    a.peasantRepairRadius = 17;
    a.peasantAutoWood = true;
    a.peasantWoodRadius = 23;
    const std::string settingsPath = br::testTempPath("settings_test.json");
    if (!br::saveSettings(settingsPath, a)) return 1;
    br::GameSettings b;
    const std::string err = br::loadSettings(settingsPath, b);
    if (!err.empty()) {
        std::printf("настройки: %s\n", err.c_str());
        return 1;
    }
    if (br::GameSettings{}.mageBehavior != 1) {
        std::printf("настройки: mageBehavior по умолчанию не 1\n");
        return 1;
    }
    if (br::GameSettings{}.squadSpeedSync ||
        br::GameSettings{}.siegeBehavior != 0 ||
        br::GameSettings{}.siegeRepositionLimit != 5) {
        std::printf("настройки: значения группы/катапульты по умолчанию\n");
        return 1;
    }
    if (b.musicVolume != 30 || b.soundVolume != 70 || b.gameSpeed != 200 ||
        b.musicMode != 2 || b.musicTrack != 4 ||
        !b.musicAutoNext || !b.musicShuffle || b.musicLoop ||
        b.commandKeys != a.commandKeys || b.cameraKeys != a.cameraKeys ||
        b.mouseSelect != a.mouseSelect || b.mouseOrder != a.mouseOrder ||
        b.showUnitStanceBadges != a.showUnitStanceBadges ||
        b.showUnselectedStanceBadges != a.showUnselectedStanceBadges ||
        b.fullscreen != a.fullscreen || b.resolution != a.resolution ||
        b.uiScale != a.uiScale ||
        b.peasantMineSearch != a.peasantMineSearch ||
        b.peasantWaitTicks != a.peasantWaitTicks ||
        b.peasantPassWaiting != a.peasantPassWaiting ||
        b.mageBehavior != a.mageBehavior ||
        b.squadSpeedSync != a.squadSpeedSync ||
        b.squadMaxStretch != a.squadMaxStretch ||
        b.siegeBehavior != a.siegeBehavior ||
        b.siegeRepositionLimit != a.siegeRepositionLimit ||
        b.attackerLimitAutoChase != a.attackerLimitAutoChase ||
        b.attackerAutoChaseLimit != a.attackerAutoChaseLimit ||
        b.peasantAutoRepair != a.peasantAutoRepair ||
        b.peasantRepairRadius != a.peasantRepairRadius ||
        b.peasantAutoWood != a.peasantAutoWood ||
        b.peasantWoodRadius != a.peasantWoodRadius) {
        std::printf("настройки: файл не совпал\n");
        return 1;
    }

    // 2. Экран: клик по «>» первой строки и по «Готово».
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("настройки: нет видео — пропуск\n");
        return 0;
    }
    SDL_Window* w = SDL_CreateWindow("settings-test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (!ren) {
        std::printf("настройки: нет рендерера — пропуск\n");
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return 0;
    }
    bool ok = false;
    {
        br::FontAtlas font;
        if (font.load(ren, "assets/data/wfont.png")) {
            const int savedW = kWidth;
            const int savedH = kHeight;
            br::GameSettings g;
            g.musicVolume = 50;
            g.fullscreen = false;
            g.resolution = 2;
            g.uiScale = 100;
            const std::vector<br::SettingsRowRect> rows = br::settingsLayout();
            SDL_Event plus{};
            plus.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            plus.button.button = SDL_BUTTON_LEFT;
            plus.button.x = rows[0].plus.x + 2.0f;
            plus.button.y = rows[0].plus.y + 2.0f;
            SDL_PushEvent(&plus);
            const SDL_FRect done = br::settingsDoneRect();
            SDL_Event back{};
            back.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            back.button.button = SDL_BUTTON_LEFT;
            back.button.x = done.x + 2.0f;
            back.button.y = done.y + 2.0f;
            SDL_PushEvent(&back);
            br::runSettings(ren, font, g, nullptr, nullptr);
            ok = (g.musicVolume == 55);
            kWidth = savedW;
            kHeight = savedH;

            // 2b. Отдельный экран «Настройки поведения»: RIGHT меняет
            // профиль, Esc возвращает.
            {
                br::GameSettings pg;
                SDL_Event right{};
                right.type = SDL_EVENT_KEY_DOWN;
                right.key.scancode = SDL_SCANCODE_RIGHT;
                SDL_PushEvent(&right);
                SDL_Event esc{};
                esc.type = SDL_EVENT_KEY_DOWN;
                esc.key.scancode = SDL_SCANCODE_ESCAPE;
                SDL_PushEvent(&esc);
                br::runPeasantSettings(ren, font, pg);
                ok = ok && pg.peasantMineSearch == 2 &&
                     pg.peasantWaitTicks == 15;
            }

            // 2c. Раздел «Маги»: последний пункт переключает режим.
            {
                br::GameSettings mg;
                for (int i = 0; i < 9; ++i) {
                    SDL_Event down{};
                    down.type = SDL_EVENT_KEY_DOWN;
                    down.key.scancode = SDL_SCANCODE_DOWN;
                    SDL_PushEvent(&down);
                }
                SDL_Event right{};
                right.type = SDL_EVENT_KEY_DOWN;
                right.key.scancode = SDL_SCANCODE_RIGHT;
                SDL_PushEvent(&right);
                SDL_Event esc{};
                esc.type = SDL_EVENT_KEY_DOWN;
                esc.key.scancode = SDL_SCANCODE_ESCAPE;
                SDL_PushEvent(&esc);
                br::runPeasantSettings(ren, font, mg);
                ok = ok && mg.mageBehavior == 2;
            }

            // 3. Экран выбора мелодии: клики по галочкам и 2-му треку.
            const std::vector<br::MusicTrackInfo> testTracks = {
                {"Тема 1", "assets/music/01.wav"},
                {"Тема 2", "assets/music/02.wav"},
            };
            g.musicAutoNext = false;
            g.musicShuffle = false;
            g.musicLoop = true;

            constexpr float kListW = 540.0f;
            const float listX = (float(kWidth) - kListW) / 2.0f;
            const float cbY = float(kHeight) * 0.17f;
            const float cbW = (kListW - 20.0f) / 3.0f;
            for (int c = 0; c < 3; ++c) {
                SDL_Event clickCb{};
                clickCb.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickCb.button.button = SDL_BUTTON_LEFT;
                clickCb.button.x = listX + float(c) * (cbW + 10.0f) + 8.0f;
                clickCb.button.y = cbY + 8.0f;
                SDL_PushEvent(&clickCb);
            }

            // Нажатие клавиши '2' возвращает musicShuffle обратно в false.
            SDL_Event keyToggle2{};
            keyToggle2.type = SDL_EVENT_KEY_DOWN;
            keyToggle2.key.scancode = SDL_SCANCODE_2;
            SDL_PushEvent(&keyToggle2);

            const float y0 = cbY + 26.0f + 14.0f;
            const float secondRowY = y0 + 26.0f + 5.0f;
            SDL_Event pickTrack{};
            pickTrack.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            pickTrack.button.button = SDL_BUTTON_LEFT;
            pickTrack.button.x = listX + 10.0f;
            pickTrack.button.y = secondRowY + 10.0f;
            SDL_PushEvent(&pickTrack);

            SDL_Event finishTrack{};
            finishTrack.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            finishTrack.button.button = SDL_BUTTON_LEFT;
            finishTrack.button.x = (float(kWidth) - 160.0f) / 2.0f + 10.0f;
            finishTrack.button.y = float(kHeight) * 0.84f + 10.0f;
            SDL_PushEvent(&finishTrack);

            const bool trackChanged =
                br::runTrackSelect(ren, font, g, nullptr, testTracks);
            if (!trackChanged || g.musicTrack != 1 || g.musicMode != 1 ||
                !g.musicAutoNext || g.musicShuffle || g.musicLoop) {
                std::printf(
                    "настройки: runTrackSelect не применил трек или галочки\n");
                ok = false;
            }

            {
                g.commandKeys = {"R", "T", "Y", "U", "I", "O"};
                constexpr float kListW = 520.0f;
                constexpr float kItemH = 30.0f;
                constexpr float kItemGap = 6.0f;
                const float x0 = (float(kWidth) - kListW) / 2.0f;
                const float y0 = float(kHeight) * 0.25f;

                SDL_Event clickSlot0{};
                clickSlot0.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickSlot0.button.button = SDL_BUTTON_LEFT;
                clickSlot0.button.x = x0 + 20.0f;
                clickSlot0.button.y = y0 + 10.0f;
                SDL_PushEvent(&clickSlot0);

                SDL_Event keyT{};
                keyT.type = SDL_EVENT_KEY_DOWN;
                keyT.key.scancode = SDL_SCANCODE_T;
                SDL_PushEvent(&keyT);

                SDL_Event clickSlot2{};
                clickSlot2.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickSlot2.button.button = SDL_BUTTON_LEFT;
                clickSlot2.button.x = x0 + 20.0f;
                clickSlot2.button.y =
                    y0 + 2.0f * (kItemH + kItemGap) + 10.0f;
                SDL_PushEvent(&clickSlot2);

                SDL_Event keyZ{};
                keyZ.type = SDL_EVENT_KEY_DOWN;
                keyZ.key.scancode = SDL_SCANCODE_Z;
                SDL_PushEvent(&keyZ);

                const float btnW = 190.0f;
                const float btnGap = 24.0f;
                const float btnsX =
                    (float(kWidth) - (btnW * 2.0f + btnGap)) / 2.0f;
                const float btnsY = float(kHeight) * 0.78f;
                SDL_Event clickDone{};
                clickDone.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickDone.button.button = SDL_BUTTON_LEFT;
                clickDone.button.x = btnsX + btnW + btnGap + 20.0f;
                clickDone.button.y = btnsY + 10.0f;
                SDL_PushEvent(&clickDone);

                const bool keysChanged =
                    br::runCommandKeys(ren, font, g);
                const std::array<std::string, 6> expectedSwap = {
                    "T", "R", "Z", "U", "I", "O"};
                if (!keysChanged || g.commandKeys != expectedSwap) {
                    std::printf("настройки: runCommandKeys swap не совпал\n");
                    ok = false;
                }

                SDL_Event clickReset{};
                clickReset.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickReset.button.button = SDL_BUTTON_LEFT;
                clickReset.button.x = btnsX + 20.0f;
                clickReset.button.y = btnsY + 10.0f;
                SDL_PushEvent(&clickReset);
                SDL_PushEvent(&clickDone);
                br::runCommandKeys(ren, font, g);
                const std::array<std::string, 6> expectedDefault = {
                    "R", "T", "Y", "U", "I", "O"};
                if (g.commandKeys != expectedDefault) {
                    std::printf(
                        "настройки: сброс по умолчанию не сработал\n");
                    ok = false;
                }

                // Камера/скорость/мышь: I в «вверх», F8 в «быстрее»,
                // СКМ как кнопка выбора.
                g.cameraKeys = {"W", "S", "A", "D", "PageDown", "PageUp"};
                g.mouseSelect = "LEFT";
                g.mouseOrder = "RIGHT";
                constexpr float kCamListW = 560.0f;
                const float cx0 = (float(kWidth) - kCamListW) / 2.0f;
                const float cy0 = float(kHeight) * 0.20f;
                constexpr float kCtrlItemH = 26.0f;
                constexpr float kCtrlItemGap = 5.0f;
                SDL_Event camSlot0{};
                camSlot0.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                camSlot0.button.button = SDL_BUTTON_LEFT;
                camSlot0.button.x = cx0 + 20.0f;
                camSlot0.button.y = cy0 + 10.0f;
                SDL_PushEvent(&camSlot0);
                SDL_Event keyI{};
                keyI.type = SDL_EVENT_KEY_DOWN;
                keyI.key.scancode = SDL_SCANCODE_I;
                SDL_PushEvent(&keyI);

                SDL_Event speedUpRow{};
                speedUpRow.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                speedUpRow.button.button = SDL_BUTTON_LEFT;
                speedUpRow.button.x = cx0 + 20.0f;
                speedUpRow.button.y =
                    cy0 + 5.0f * (kCtrlItemH + kCtrlItemGap) + 10.0f;
                SDL_PushEvent(&speedUpRow);
                SDL_Event keyF8{};
                keyF8.type = SDL_EVENT_KEY_DOWN;
                keyF8.key.scancode = SDL_SCANCODE_F8;
                SDL_PushEvent(&keyF8);

                SDL_Event mouseRow{};
                mouseRow.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                mouseRow.button.button = SDL_BUTTON_LEFT;
                mouseRow.button.x = cx0 + 20.0f;
                mouseRow.button.y =
                    cy0 + 6.0f * (kCtrlItemH + kCtrlItemGap) + 10.0f;
                SDL_PushEvent(&mouseRow);
                SDL_Event midBtn{};
                midBtn.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                midBtn.button.button = SDL_BUTTON_MIDDLE;
                SDL_PushEvent(&midBtn);
                const float ctrlBtnsY = float(kHeight) * 0.80f;
                SDL_Event clickCtrlDone{};
                clickCtrlDone.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                clickCtrlDone.button.button = SDL_BUTTON_LEFT;
                clickCtrlDone.button.x = btnsX + btnW + btnGap + 20.0f;
                clickCtrlDone.button.y = ctrlBtnsY + 10.0f;
                SDL_PushEvent(&clickCtrlDone);

                const bool controlsChanged =
                    br::runControlKeys(ren, font, g);
                const std::array<std::string, 6> expectedCam = {
                    "I", "S", "A", "D", "PageDown", "F8"};
                if (!controlsChanged || g.cameraKeys != expectedCam ||
                    g.mouseSelect != "MIDDLE" ||
                    g.mouseOrder != "RIGHT") {
                    std::printf(
                        "настройки: камера/скорость/мышь не применились\n");
                    ok = false;
                }

                SDL_Event camReset{};
                camReset.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                camReset.button.button = SDL_BUTTON_LEFT;
                camReset.button.x = btnsX + 20.0f;
                camReset.button.y = ctrlBtnsY + 10.0f;
                SDL_PushEvent(&camReset);
                SDL_PushEvent(&clickCtrlDone);
                br::runControlKeys(ren, font, g);
                if (g.cameraKeys != std::array<std::string, 6>{
                                        "W", "S", "A", "D", "PageDown",
                                        "PageUp"} ||
                    g.mouseSelect != "LEFT" ||
                    g.mouseOrder != "RIGHT") {
                    std::printf(
                        "настройки: сброс камеры/скорости/мыши не сработал\n");
                    ok = false;
                }
            }

            // 4. Панель WBAR не растёт вместе с разрешением: меняется только
            // обзор карты (логические kWidth/kHeight выставляются напрямую).
            {
                kWidth = 1280;
                kHeight = 720;
                const PanelFrame pf720 = panelFrame(kWidth, kHeight);
                const SDL_FRect vp720 = gameViewportRect(kWidth, kHeight);
                kWidth = 1920;
                kHeight = 1080;
                const PanelFrame pf1080 = panelFrame(kWidth, kHeight);
                const SDL_FRect vp1080 = gameViewportRect(kWidth, kHeight);
                kWidth = 640;
                kHeight = 480;
                const PanelFrame pfLow = panelFrame(kWidth, kHeight);
                kWidth = savedW;
                kHeight = savedH;
                if (pf720.scale != 3.0f || pf1080.scale != 3.0f ||
                    pfLow.scale != 2.0f || pf720.w != pf1080.w ||
                    vp1080.w <= vp720.w || vp1080.h <= vp720.h) {
                    std::printf(
                        "настройки: масштаб панели зависит от разрешения\n");
                    ok = false;
                }
            }

            // 5. applyDisplaySettings: логический экран сжимается от uiScale,
            // а презентация и размеры окна настраиваются согласованно.
            {
                SDL_Window* dw = SDL_CreateWindow("display-test", 1280, 720,
                                                  SDL_WINDOW_HIDDEN);
                SDL_Renderer* dren =
                    dw ? SDL_CreateRenderer(dw, nullptr) : nullptr;
                if (!dw || !dren) {
                    std::printf("настройки: нет окна для проверки экрана\n");
                    ok = false;
                } else {
                    br::GameSettings dg;
                    dg.fullscreen = false;
                    dg.resolution = 2;
                    dg.uiScale = 100;
                    br::applyDisplaySettings(dw, dren, dg, true);
                    const int lw100 = kWidth;
                    const int lh100 = kHeight;
                    int pw = 0;
                    int ph = 0;
                    SDL_RendererLogicalPresentation mode =
                        SDL_LOGICAL_PRESENTATION_DISABLED;
                    SDL_GetRenderLogicalPresentation(dren, &pw, &ph, &mode);
                    const float want100 = (lh100 >= 600) ? 3.0f : 2.0f;
                    if (lw100 < 640 || lh100 < 480 ||
                        panelFrame(kWidth, kHeight).scale != want100 || pw != lw100 ||
                        ph != lh100 ||
                        mode != SDL_LOGICAL_PRESENTATION_LETTERBOX) {
                        std::printf("настройки: applyDisplaySettings 100%%\n");
                        ok = false;
                    }
                    dg.uiScale = 150;
                    br::applyDisplaySettings(dw, dren, dg, false);
                    const float want150 = (kHeight >= 600) ? 3.0f : 2.0f;
                    if (kWidth >= lw100 || kHeight >= lh100 ||
                        panelFrame(kWidth, kHeight).scale != want150) {
                        std::printf("настройки: applyDisplaySettings 150%%\n");
                        ok = false;
                    }

                    // 6. Нецелый масштаб (125 %): текст рисуется в физических
                    // пикселях. «P_» даёт bbox 19×9 (P: 7×7 логических,
                    // «_»: 8×1), а не 16×8, как при логическом NEAREST.
                    dg.uiScale = 125;
                    br::applyDisplaySettings(dw, dren, dg, false);
                    br::FontAtlas testFont;
                    if (!testFont.load(dren, "assets/data/wfont.png")) {
                        std::printf("настройки: шрифт 125%% не загружен\n");
                        ok = false;
                    } else {
                        SDL_SetRenderDrawColor(dren, 0, 0, 0, 255);
                        SDL_RenderClear(dren);
                        testFont.draw(dren, 10.0f, 10.0f, 1, "P_",
                                      SDL_Color{255, 255, 255, 255});
                        SDL_Surface* shot = SDL_RenderReadPixels(dren, nullptr);
                        int x0 = 1 << 20, y0 = 1 << 20, x1 = -1, y1 = -1;
                        if (shot && (!SDL_MUSTLOCK(shot) ||
                                     SDL_LockSurface(shot))) {
                            const SDL_PixelFormatDetails* fmt =
                                SDL_GetPixelFormatDetails(shot->format);
                            for (int y = 0; y < shot->h; ++y) {
                                const Uint8* row =
                                    static_cast<const Uint8*>(shot->pixels) +
                                    std::size_t(y) * std::size_t(shot->pitch);
                                for (int x = 0; x < shot->w; ++x) {
                                    Uint32 px = 0;
                                    std::memcpy(
                                        &px,
                                        row + std::size_t(x) *
                                                  fmt->bytes_per_pixel,
                                        fmt->bytes_per_pixel);
                                    Uint8 r = 0, g = 0, b = 0, a = 0;
                                    SDL_GetRGBA(px, fmt, nullptr, &r, &g, &b, &a);
                                    if (int(r) + int(g) + int(b) > 30) {
                                        x0 = std::min(x0, x);
                                        y0 = std::min(y0, y);
                                        x1 = std::max(x1, x);
                                        y1 = std::max(y1, y);
                                    }
                                }
                            }
                            if (SDL_MUSTLOCK(shot)) SDL_UnlockSurface(shot);
                        }
                        if (shot) SDL_DestroySurface(shot);
                        const int bw = (x1 >= x0) ? (x1 - x0 + 1) : 0;
                        const int bh = (y1 >= y0) ? (y1 - y0 + 1) : 0;
                        if (bw != 19 || bh != 9) {
                            std::printf(
                                "настройки: текст 125%% — bbox %dx%d, ждали 19x9\n",
                                bw, bh);
                            ok = false;
                        }
                    }
                    SDL_DestroyRenderer(dren);
                    SDL_DestroyWindow(dw);
                }
                kWidth = savedW;
                kHeight = savedH;
            }

            // 6. Строки 8/9: переключатели значков получили кнопки «<»/«>».
            {
                br::GameSettings t;
                t.showUnitStanceBadges = true;
                t.showUnselectedStanceBadges = true;
                const std::vector<br::SettingsRowRect> rws =
                    br::settingsLayout();
                auto clickPlus = [&](int row) {
                    SDL_Event e{};
                    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                    e.button.button = SDL_BUTTON_LEFT;
                    e.button.x = rws[std::size_t(row)].plus.x + 2.0f;
                    e.button.y = rws[std::size_t(row)].plus.y + 2.0f;
                    SDL_PushEvent(&e);
                };
                clickPlus(8);  // значки режимов -> выкл
                clickPlus(8);  // значки режимов -> вкл
                clickPlus(9);  // значки невыделенных -> выкл
                const SDL_FRect doneR = br::settingsDoneRect();
                SDL_Event doneEv{};
                doneEv.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                doneEv.button.button = SDL_BUTTON_LEFT;
                doneEv.button.x = doneR.x + 2.0f;
                doneEv.button.y = doneR.y + 2.0f;
                SDL_PushEvent(&doneEv);
                br::runSettings(ren, font, t, nullptr, nullptr);
                if (!t.showUnitStanceBadges || t.showUnselectedStanceBadges) {
                    std::printf("настройки: кнопки значков 8/9 не сработали\n");
                    ok = false;
                }
            }
        }
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    std::printf("настройки: %s\n", ok ? "ок" : "мышь не сработала");
    return ok ? 0 : 1;
}

// Экран исследований: клик по «Изучить» запускает исследование.
int run_research_screen(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SimState sim = br::initSim(content);
    if (!sim.valid) {
        std::printf("исследования: состояние не собрано\n");
        return 1;
    }
    const int side = content.mission.human;
    sim.pools[std::size_t(side)].add(side, content.resources.moneyIndex, 5000);

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("исследования: нет видео — пропуск\n");
        return 0;
    }
    SDL_Window* w = SDL_CreateWindow("research-test", 320, 240,
                                     SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (!ren) {
        if (w) SDL_DestroyWindow(w);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return 0;
    }
    bool ok = false;
    {
        br::FontAtlas font;
        if (font.load(ren, "assets/data/wfont.png")) {
            const SDL_FRect study = br::researchStudyRect();
            SDL_Event a{};
            a.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            a.button.button = SDL_BUTTON_LEFT;
            a.button.x = study.x + 4.0f;
            a.button.y = study.y + 4.0f;
            SDL_PushEvent(&a);
            const SDL_FRect close = br::researchCloseRect();
            SDL_Event b{};
            b.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
            b.button.button = SDL_BUTTON_LEFT;
            b.button.x = close.x + 4.0f;
            b.button.y = close.y + 4.0f;
            SDL_PushEvent(&b);
            br::runResearch(ren, font, sim, content, side);
            const std::size_t idx = std::size_t(side * 7);
            ok = idx < sim.researchTicks.size() && sim.researchTicks[idx] > 0;
        }
    }
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    std::printf("исследования: %s\n", ok ? "ок" : "не запустилось");
    return ok ? 0 : 1;
}

// Экран итога: клик по «Заново» и «В главное меню».
int run_end(br::Content& content, std::uint32_t simSeed) {
    (void)content;
    (void)simSeed;
    const std::vector<SDL_FRect> rects = br::menuRects(3);
    int ok = 0;
    int total = 0;
    {
        br::EndMenu m;
        m.open(true);
        SDL_Event ev{};
        ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        ev.button.button = SDL_BUTTON_LEFT;
        ev.button.x = rects[0].x + 4.0f;
        ev.button.y = rects[0].y + 4.0f;
        ++total;
        if (m.handleEvent(ev) == br::EndResult::Restart) ++ok;
    }
    {
        br::EndMenu m;
        m.open(false);
        SDL_Event ev{};
        ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        ev.button.button = SDL_BUTTON_LEFT;
        ev.button.x = rects[1].x + 4.0f;
        ev.button.y = rects[1].y + 4.0f;
        ++total;
        if (m.handleEvent(ev) == br::EndResult::MainMenu) ++ok;
    }
    std::printf("экран итога: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Миссии: каталог читается, кампания отсортирована по номерам.
int run_missions(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    const std::vector<br::MissionEntry> list =
        br::listCampaignMissions(&content.manifest);
    std::printf("миссии: найдено %zu\n", list.size());
    if (list.size() != 32) {
        std::printf("миссии: ожидали 32 уровня кампании\n");
        return 1;
    }
    int expectedNumber = 1;
    for (std::size_t i = 0; i < list.size(); ++i) {
        const std::string wantCampaign = i < 16 ? "human" : "kung";
        const int wantNumber = expectedNumber;
        if (list[i].campaign != wantCampaign ||
            list[i].number != wantNumber) {
            std::printf("миссии: нарушен порядок на %zu: %s %d\n", i,
                        list[i].campaign.c_str(), list[i].number);
            return 1;
        }
        if (++expectedNumber > 16) expectedNumber = 1;
    }
    const std::vector<br::MissionEntry> all = br::listMissions();
    if (all.size() <= list.size()) {
        std::printf("миссии: полный список не содержит legacy\n");
        return 1;
    }
    for (const br::MissionEntry& m : list)
        std::printf("  %s %s\n", m.id.c_str(), m.name.c_str());
    return 0;
}

// Отладка: ресурсы, технологии, юнит, убийство, здание.
int run_debug(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SimState sim = br::initSim(content);
    if (!sim.valid) {
        std::printf("отладка: состояние не собрано\n");
        return 1;
    }
    const int side = content.mission.human;
    int ok = 0;
    int total = 0;

    // 1. Ресурсы.
    {
        const br::ResourcePool& p = sim.pools[std::size_t(side)];
        const int kind = p.kindOfRole("money");
        const int before = kind >= 0 ? p.amount(side, kind) : 0;
        br::debugAddResources(sim, side, content, 500, 300);
        const int after = p.amount(side, kind);
        ++total;
        if (after == before + 500) ++ok;
    }
    // 2. Технологии.
    {
        br::debugSetTech(sim, content, side, "blade", 2);
        ++total;
        if (sim.research[side].blade == 2) ++ok;
    }
    // 3. Создание юнита.
    int unitId = -1;
    {
        const std::size_t before = sim.units.size();
        unitId = br::debugSpawnUnit(sim, content, side, 4, 10, 10);
        ++total;
        if (sim.units.size() == before + 1 && unitId >= 0) ++ok;
    }
    // 4. Убийство.
    {
        br::debugKillSelected(sim, {unitId});
        bool dead = false;
        for (const br::UnitState& u : sim.units)
            if (u.id == unitId) dead = !u.alive;
        ++total;
        if (dead) ++ok;
    }
    // 5. Постройка.
    {
        const std::size_t before = sim.buildings.size();
        const int id = br::debugBuildBuilding(sim, content, side, 8, 12, 12);
        ++total;
        if (id >= 0 && sim.buildings.size() == before + 1) ++ok;
    }

    // 5b. На уровне 2 hmaxB2=0: «Развитие» не должно тратить золото.
    {
        int mainId = -1;
        for (const br::BuildingState& b : sim.buildings) {
            const br::BuildingInfo* bi = content.rules.building(b.type);
            if (b.alive && b.owner == side && bi && bi->key == "main") {
                mainId = b.id;
                break;
            }
        }
        ++total;
        bool disabled = false;
        if (mainId >= 0) {
            const std::vector<CmdButton> cmds = buildCommands(
                sim, content, {}, mainId, side, nullptr, UiContext{});
            for (const CmdButton& cb : cmds) {
                if (cb.kind == CmdKind::Research &&
                    cb.name == "Развитие") {
                    disabled = !cb.enabled &&
                               cb.disabledReason.find("развитие") !=
                                   std::string::npos;
                    break;
                }
            }
        }
        if (disabled) ++ok;
    }

    // 6. Мышь на экране отладки: «+» и «−» у золота, «Построить здание»
    //    возвращает запрос установки, «Закрыть» закрывает экран.
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::printf("отладка: нет видео — пропуск мыши\n");
        std::printf("отладка: %d из %d\n", ok, total);
        return ok == total ? 0 : 1;
    }
    SDL_Window* w = SDL_CreateWindow("debug-test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* ren = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
    if (ren) {
        br::FontAtlas font;
        if (font.load(ren, "assets/data/wfont.png")) {
            const float x0 = float(kWidth) * 0.16f;
            const float totalW = float(kWidth) * 0.68f;
            const float colGap = 20.0f;
            const float rowW = (totalW - colGap) * 0.5f;
            const float y0 = float(kHeight) * 0.07f;
            const float step = 24.0f + 2.0f;
            const float headerH = 20.0f;
            // Те же заголовки и две колонки, что и в экране: 0..13 слева,
            // 14..20 справа.
            auto xFor = [&](int row) {
                return x0 + (row >= 14 ? rowW + colGap : 0.0f);
            };
            auto yFor = [&](int row) {
                const int colStart = row >= 14 ? 14 : 0;
                float y = y0;
                for (int i = colStart; i < row; ++i) {
                    if (i == 0 || i == 2 || i == 9 || i == 12 || i == 14 ||
                        i == 18)
                        y += headerH;
                    y += step;
                }
                if (row == 0 || row == 2 || row == 9 || row == 12 ||
                    row == 14 || row == 18)
                    y += headerH;
                return y;
            };
            auto pushClick = [&](float x, float y) {
                SDL_Event e{};
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                e.button.button = SDL_BUTTON_LEFT;
                e.button.x = x;
                e.button.y = y;
                SDL_PushEvent(&e);
            };
            const float plusX = x0 + rowW - 20.0f - 6.0f + 5.0f;
            const float minusX = x0 + rowW - 2.0f * 20.0f - 10.0f + 5.0f;
            const float rowY = yFor(0) + 12.0f;
            const float rightX = xFor(15) + 30.0f;
            // Дадим денег, чтобы «−» было что списывать.
            br::debugAddResources(sim, side, content, 500, 0);
            const int moneyBefore = sim.pools[std::size_t(side)].amount(
                side, sim.pools[std::size_t(side)].kindOfRole("money"));
            pushClick(plusX, rowY);      // «+» золото
            pushClick(minusX, rowY);     // «−» золото
            pushClick(minusX, rowY);     // «−» ещё раз
            pushClick(rightX, yFor(15) + 12.0f);   // «Бессмертие: ВКЛ»
            // Закрываем экран, иначе цикл не завершится.
            pushClick(xFor(20) + 30.0f, yFor(20) + 12.0f);
            Camera cam;
            br::DebugRequest req;
            bool fogOn = true;
            bool ran = br::runDebugMenu(ren, font, sim, content, {}, side, fogOn, req);
            (void)ran;
            const int moneyAfter = sim.pools[std::size_t(side)].amount(
                side, sim.pools[std::size_t(side)].kindOfRole("money"));
            ++total;
            if (moneyAfter == moneyBefore - 100 && sim.godMode) ++ok;
            std::printf("мышь: золото %d -> %d (ждали %d)\n", moneyBefore,
                        moneyAfter, moneyBefore - 100);

            // «Построить здание» → запрос, а не постройка сразу.
            br::DebugRequest req2;
            pushClick(xFor(13) + 30.0f, yFor(13) + 12.0f);
            const std::size_t bldBefore = sim.buildings.size();
            bool fogOn2 = true;
            br::runDebugMenu(ren, font, sim, content, {}, side,
                             fogOn2, req2);
            ++total;
            if (req2.buildType >= 0 && sim.buildings.size() == bldBefore) ++ok;
            std::printf("мышь: запрос здания %d, зданий %zu\n", req2.buildType,
                        sim.buildings.size());

            // «Закрыть» закрывает экран (без запроса).
            br::DebugRequest req3;
            pushClick(xFor(20) + 30.0f, yFor(20) + 12.0f);
            bool fogOn3 = true;
            br::runDebugMenu(ren, font, sim, content, {}, side,
                             fogOn3, req3);
            ++total;
            if (req3.spawnType < 0 && req3.buildType < 0) ++ok;
            std::printf("мышь: закрытие %d/%d\n", req3.spawnType,
                        req3.buildType);

            // «Выиграть миссию» видна и срабатывает.
            ++total;
            const bool winVisible =
                yFor(17) >= 0.0f && yFor(17) + 24.0f <= float(kHeight) &&
                xFor(17) >= 0.0f && xFor(17) + rowW <= float(kWidth);
            br::DebugRequest req4;
            pushClick(xFor(17) + 30.0f, yFor(17) + 12.0f);
            bool fogOn4 = true;
            br::runDebugMenu(ren, font, sim, content, {}, side,
                             fogOn4, req4);
            if (winVisible && req4.winMission) ++ok;
            std::printf("мышь: выиграть видно=%d запрос=%d\n",
                        int(winVisible), int(req4.winMission));
        }
    }
    if (ren) SDL_DestroyRenderer(ren);
    if (w) SDL_DestroyWindow(w);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);

    // 7. Постройка блокирует клетки для пути.
    {
        const std::size_t before = sim.buildings.size();
        br::debugBuildBuilding(sim, content, side, 8, 14, 14);
        ++total;
        bool blocked = false;
        if (sim.grid.width > 0)
            blocked = sim.grid.blocked[std::size_t(14) * std::size_t(sim.grid.width) +
                                       std::size_t(14)] != 0;
        if (sim.buildings.size() == before + 1 && blocked) ++ok;
    }
    std::printf("отладка: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Лимиты миссии и условия найма.
// Лимиты миссии (стартовые уровни) и условия найма.
int run_limits(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    int ok = 0;
    int total = 0;

    // 1. Секция LEVEL разобрана.
    ++total;
    if (content.limits.valid) ++ok;

    // 2. Стартовые уровни переносятся в состояние симуляции.
    const int side = content.mission.human;
    content.limits.sides[side].archer = 2;
    content.limits.sides[side].blade = 1;
    // Тест проверяет именно требование лесопилки, а не лимит крепости.
    content.limits.sides[side].tower = 4;
    br::SimState sim = br::initSim(content);
    ++total;
    if (sim.valid && sim.research[side].archer == 2 &&
        sim.research[side].blade == 1)
        ++ok;

    // 3. Форт без лесопилки не предлагает лучника.
    const int fortId = br::debugBuildBuilding(sim, content, side, 1, 20, 20);
    std::vector<int> sel;
    std::vector<CmdButton> btns =
        buildCommands(sim, content, sel, fortId, side);
    auto hasType = [&](const std::vector<CmdButton>& v, int type) {
        for (const CmdButton& b : v)
            if (b.unitType == type && b.enabled) return true;
        return false;
    };
    ++total;
    if (!hasType(btns, 3)) ++ok;

    // 4. С лесопилкой лучник появляется.
    br::debugBuildBuilding(sim, content, side, 2, 24, 24);
    btns = buildCommands(sim, content, sel, fortId, side);
    ++total;
    if (hasType(btns, 3)) ++ok;

    std::printf("лимиты: %d из %d\n", ok, total);
    return ok == total ? 0 : 1;
}

// Лес конечен: после ходки дерево становится пнём (тайл 6).
int run_stump(br::Content& content, std::uint32_t simSeed) {
    (void)simSeed;
    br::SimState sim = br::initSim(content);
    if (!sim.valid) return 1;
    const int side = content.mission.human;
    int worker = -1;
    for (const br::UnitState& u : sim.units)
        if (u.owner == side && u.alive && u.type < 3) {
            worker = u.id;
            break;
        }
    if (worker < 0) {
        std::printf("пни: нет рабочего\n");
        return 1;
    }
    if (!br::orderHarvest(sim, content, worker, false)) {
        std::printf("пни: нет леса\n");
        return 1;
    }
    int treeX = -1;
    int treeY = -1;
    for (const br::UnitState& u : sim.units)
        if (u.id == worker) {
            treeX = u.harvestX;
            treeY = u.harvestY;
        }
    // Прокручиваем до срубки (рубка 240 тиков + дорога).
    for (int i = 0; i < 4000 && sim.felledTrees.empty(); ++i)
        br::stepSim(sim, content);
    int ok = 1;
    if (sim.felledTrees.empty()) {
        std::printf("пни: дерево не срублено\n");
        return 1;
    }
    br::applyFelledTrees(sim, content);
    const int tile =
        content.map.tile(std::uint16_t(treeX), std::uint16_t(treeY));
    std::printf("пни: клетка (%d,%d) тайл %d\n", treeX, treeY, tile);
    if (tile != 6) ok = 0;

    // Кромки леса: срубаем нижнее дерево из полосы 61/62/63.
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    if (w > 10 && h > 10) {
        content.map.tiles[std::size_t(4) * w + 5] = 61;
        content.map.tiles[std::size_t(5) * w + 5] = 62;
        content.map.tiles[std::size_t(6) * w + 5] = 63;
        sim.felledTrees.push_back(br::FelledTree{5, 6});
        br::applyFelledTrees(sim, content);
        const int above = content.map.tile(5, 5);
        std::printf("пни: кромка над срубленным деревом -> тайл %d "
                    "(ожидалось 63)\n",
                    above);
        if (above != 63) ok = 0;
    }

    return ok ? 0 : 1;
}

// Проверка автопоиска рудника после выработки: профили радиуса/пути,
// разведанность и реальный 3×3-footprint (путь в центр не работает).
int testMineDepletedRadius() {
    br::Content content;
    const std::string err = br::data::loadGameContent(
        "assets/manifest.json", "assets/levels/level_human_02.json", content);
    if (!err.empty()) {
        std::fprintf(stderr, "testMineDepletedRadius: %s\n", err.c_str());
        return 1;
    }

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    auto addBuilding = [&](br::SimState& sim, const br::BuildingInfo& info,
                           int owner, int cx, int cy, int stock) {
        br::BuildingState b;
        b.id = sim.nextBuildingId++;
        b.type = info.id;
        b.owner = owner;
        b.size = info.size;
        b.hp = info.health;
        b.stock = stock;
        b.alive = true;
        b.cx = cx;
        b.cy = cy;
        sim.buildings.push_back(b);
    };

    auto runCase = [&](int mineX, int mineY, bool revealCorner, bool maze,
                       int& outX, int& outY, int& outAction,
                       int policy = 1) -> bool {
        br::Content tc = content;
        tc.map.width = 64;
        tc.map.height = 64;
        tc.map.tiles.assign(64 * 64, 1);
        tc.map.tiles[std::size_t(20) * 64 + 18] = 78;   // старый рудник
        tc.map.tiles[std::size_t(mineY) * 64 + mineX] = 78;
        // Реальный 3×3-footprint: центр и восемь соседних клеток
        // непроходимы. Старый автопоиск искал путь в центр и всегда
        // получал пустой маршрут; helper должен найти кольцо 2.
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int x = mineX + dx;
                const int y = mineY + dy;
                if (x < 0 || y < 0 || x >= 64 || y >= 64) continue;
                if (dx != 0 || dy != 0)
                    tc.map.tiles[std::size_t(y) * 64 + x] = 112;
            }
        if (maze) {
            // Близкий по прямой рудник за длинной стеной: путь > 40 клеток.
            // Стена закрывает и верхний край, иначе обход сверху даёт ровно
            // 40 клеток и политика «не длиннее 40» справедливо его пропускает.
            for (int y = 0; y <= 62; ++y)
                tc.map.tiles[std::size_t(y) * 64 + 23] = 66;
        }

        br::SimState sim = br::initSim(tc, 42);
        sim.aiEnabled = 0;
        sim.peasantMineSearch = policy;
        sim.units.clear();
        sim.buildings.clear();

        const br::BuildingInfo* mainInfo = content.rules.buildingByKey("main");
        if (!mainInfo) mainInfo = content.rules.buildingByKey("main_kungi");
        const br::BuildingInfo* mineInfo = content.rules.buildingByKey("mine");
        if (!mainInfo || !mineInfo) return false;
        const int side = sim.playerSide;
        addBuilding(sim, *mainInfo, side, 20, 20, 0);
        addBuilding(sim, *mineInfo, 2, 18, 20, 0);       // выработан
        addBuilding(sim, *mineInfo, 2, mineX, mineY, 50);

        br::UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = side;
        w.hp = 50;
        w.alive = true;
        w.action = br::UnitAction::Idle;
        w.x = 22 * br::kCellUnits + br::kCellUnits / 2;
        w.y = 20 * br::kCellUnits + br::kCellUnits / 2;
        w.harvestMine = true;
        w.harvestPhase = 2;
        w.harvestX = 18;
        w.harvestY = 20;
        w.carryKind = content.resources.moneyIndex;
        w.carryAmount = content.resources.moneyPerTrip;
        const int wid = w.id;
        sim.units.push_back(w);
        sim.rebuildOccupancy();

        br::FogState fog;
        if (!br::initFog(fog, int(tc.map.width), int(tc.map.height)))
            return false;
        if (revealCorner) br::fogReveal(fog, mineX - 1, mineY - 1, 0);

        br::stepSim(sim, tc, &fog);
        const br::UnitState* after = sim.findUnit(wid);
        if (!after) return false;
        outX = after->harvestX;
        outY = after->harvestY;
        outAction = int(after->action);
        return true;
    };

    int x = 0;
    int y = 0;
    int action = 0;
    check("рудник: ближний неразведанный игнорируется",
          runCase(25, 20, false, false, x, y, action) && x == -1 &&
              action == int(br::UnitAction::Idle));
    check("рудник: дальний (> 20) игнорируется",
          runCase(55, 55, true, false, x, y, action) && x == -1 &&
              action == int(br::UnitAction::Idle));
    check("рудник: ближний разведанный выбран",
          runCase(25, 20, true, false, x, y, action) && x == 25 && y == 20 &&
              action == int(br::UnitAction::Move));
    check("рудник: близкий, но путь > 40 игнорируется",
          runCase(25, 20, true, true, x, y, action) && x == -1 &&
              action == int(br::UnitAction::Idle));
    check("рудник: широкий профиль (40/60) выбирает дальний",
          runCase(55, 55, true, false, x, y, action, 2) && x == 55 &&
              y == 55 && action == int(br::UnitAction::Move));
    check("рудник: профиль «выкл» не ищет даже ближний",
          runCase(25, 20, true, false, x, y, action, 0) && x == -1 &&
              action == int(br::UnitAction::Idle));

    std::printf("итог: %s\n", fails == 0 ? "автопоиск рудника ограничен"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

int runCliTest(const std::string& name, br::Content& content,
               std::uint32_t simSeed) {
    if (name == "group") return run_group(content, simSeed);
    if (name == "fight") return run_fight(content, simSeed);
    if (name == "area") return run_area(content, simSeed);
    if (name == "answer") return run_answer(content, simSeed);
    if (name == "edge") return run_edge(content, simSeed);
    if (name == "raise") return run_raise(content, simSeed);
    if (name == "fog") return run_fog(content, simSeed);
    if (name == "idle") return run_idle(content, simSeed);
    if (name == "tech") return run_tech(content, simSeed);
    if (name == "approach") return run_approach(content, simSeed);
    if (name == "triggers") return run_triggers(content, simSeed);
    if (name == "groups") return run_groups(content, simSeed);
    if (name == "economy") return run_economy(content, simSeed);
    if (name == "keys") return run_keys(content, simSeed);
    if (name == "build") return run_build(content, simSeed);
    if (name == "hire") return run_hire(content, simSeed);
    if (name == "research") return run_research(content, simSeed);
    if (name == "resources") return run_resources(content, simSeed);
    if (name == "stack") return run_stack(content, simSeed);
    if (name == "sound") return run_sound(content, simSeed);
    if (name == "menu") return run_menu(content, simSeed);
    if (name == "settings") return run_settings(content, simSeed);
    if (name == "research-screen") return run_research_screen(content, simSeed);
    if (name == "end") return run_end(content, simSeed);
    if (name == "missions") return run_missions(content, simSeed);
    if (name == "debug") return run_debug(content, simSeed);
    if (name == "limits") return run_limits(content, simSeed);
    if (name == "stump") return run_stump(content, simSeed);
    if (name == "narrow-harvest")
        return testNarrowPassageHarvestNoLoop() ? 0 : 1;
    if (name == "mine-radius") return testMineDepletedRadius();
    return -1;
}
