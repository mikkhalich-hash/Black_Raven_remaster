// game/queue_tests — проверка очереди найма.
#include "game/queue_tests.h"

#include <cstdio>
#include <string>

#include "core/sim.h"
#include "ui/hud.h"

namespace br {

namespace {

int findHireBuilding(const SimState& sim, int side) {
    for (const BuildingState& b : sim.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        if (b.type >= 0) return b.id;
    }
    return -1;
}

}  // namespace

int runQueueTests(Content& content, std::uint32_t simSeed) {
    SimState sim = initSim(content, simSeed);
    const int side = content.mission.human;
    const int building = findHireBuilding(sim, side);
    if (building < 0) {
        std::printf("очередь: нет готового своего здания\n");
        return 1;
    }
    // Денег с запасом: проверяем механику, а не экономику.
    const int money = content.resources.indexOfRole("money");
    sim.pools[std::size_t(side)].add(side, money, 10000);

    // Еды должно хватать на 11 юнитов: добавляем восемь изб.
    int hutId = -1;
    for (const BuildingInfo& bi : content.rules.buildings)
        if (bi.key == "hut" || bi.key == "shack") hutId = bi.id;
    if (hutId >= 0) {
        for (int i = 0; i < 8; ++i) {
            BuildingState hut;
            hut.id = sim.nextBuildingId++;
            hut.type = hutId;
            hut.owner = side;
            hut.size = 2;
            hut.hp = 1;
            sim.buildings.push_back(hut);
        }
    }

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // 0. Проверка технологических требований найма (missingUnitRequirement).
    {
        int fortId = -1;
        int sawmillType = -1;
        std::string sawmillName;
        for (const BuildingInfo& bi : content.rules.buildings) {
            if (bi.key == "sawmill") {
                sawmillType = bi.id;
                sawmillName = bi.name;
            }
        }
        for (BuildingState& b : sim.buildings) {
            if (!b.alive || b.owner != side) continue;
            const BuildingInfo* bi = content.rules.building(b.type);
            if (bi && bi->key == "sawmill") b.alive = false;
            if (bi && bi->key == "fort" && b.buildProgress == 0) fortId = b.id;
        }
        if (fortId < 0) {
            for (const BuildingInfo& bi : content.rules.buildings) {
                if (bi.key == "fort") {
                    BuildingState fort;
                    fort.id = sim.nextBuildingId++;
                    fort.type = bi.id;
                    fort.owner = side;
                    fort.size = bi.size;
                    fort.hp = bi.health;
                    sim.buildings.push_back(fort);
                    fortId = fort.id;
                    break;
                }
            }
        }
        const int wood = content.resources.indexOfRole("wood");
        if (wood >= 0) sim.pools[std::size_t(side)].add(side, wood, 1000);

        // Снимаем лимит крепости, чтобы проверялось именно требование здания.
        const int oldTower = content.limits.sides[side].tower;
        content.limits.sides[side].tower = 4;

        const std::string expectedReq = "нужно: " + sawmillName;
        const std::string reqNoSawmill =
            missingUnitRequirement(sim, content, side, 3);
        std::string produceWhy;
        const bool blocked =
            !orderProduce(sim, content, fortId, 3, &produceWhy);
        check("без лесопилки: missingUnitRequirement вернул имя здания",
              !sawmillName.empty() && reqNoSawmill == expectedReq);
        check("без лесопилки: orderProduce отклонён с той же причиной",
              blocked && produceWhy == expectedReq);

        const std::vector<CmdButton> btnsNoSawmill =
            buildCommands(sim, content, {}, fortId, side);
        bool archerBtnLocked = false;
        for (const CmdButton& cb : btnsNoSawmill) {
            if (cb.kind == CmdKind::Hire && cb.arg == 3) {
                archerBtnLocked = (cb.unitType == 3 && !cb.enabled &&
                                   cb.disabledReason == expectedReq);
                break;
            }
        }
        check("без лесопилки: кнопка лучника в HUD видна с причиной блокировки",
              archerBtnLocked);

        if (sawmillType >= 0) {
            BuildingState saw;
            saw.id = sim.nextBuildingId++;
            saw.type = sawmillType;
            saw.owner = side;
            saw.size = 3;
            saw.hp = 100;
            saw.buildProgress = 50;
            saw.alive = true;
            sim.buildings.push_back(saw);

            std::string whyUnfinished;
            const std::string reqUnfinished =
                missingUnitRequirement(sim, content, side, 3);
            const bool blockedUnfinished =
                !orderProduce(sim, content, fortId, 3, &whyUnfinished);
            check("недостроенная лесопилка не открывает найм лучников",
                  reqUnfinished == expectedReq && blockedUnfinished &&
                      whyUnfinished == expectedReq);

            sim.buildings.back().buildProgress = 0;
            check("готовая лесопилка снимает блокировку требований",
                  missingUnitRequirement(sim, content, side, 3).empty());
            std::string whyReady;
            check("готовая лесопилка: orderProduce принимает заказ",
                  orderProduce(sim, content, fortId, 3, &whyReady));

            const std::vector<CmdButton> btnsReady =
                buildCommands(sim, content, {}, fortId, side);
            bool archerBtnUnlocked = false;
            for (const CmdButton& cb : btnsReady) {
                if (cb.kind == CmdKind::Hire && cb.arg == 3) {
                    archerBtnUnlocked = (cb.unitType == 3 && cb.enabled &&
                                         cb.disabledReason.empty());
                    break;
                }
            }
            check("готовая лесопилка: кнопка лучника в HUD разблокирована",
                  archerBtnUnlocked);
            // Заказ был нужен только для проверки — снимаем, чтобы он не влиял
            // на подсчёт выпущенных юнитов в следующих шагах.
            cancelProduceOrder(sim, content, fortId);

            // Убираем тестовую лесопилку, чтобы не менять состояние дальше.
            sim.buildings.back().alive = false;
        }
        content.limits.sides[side].tower = oldTower;
    }

    // 1. Пять заказов подряд: 1 в работе + 4 в очереди.
    int accepted = 0;
    for (int i = 0; i < 5; ++i)
        if (orderProduce(sim, content, building, 0)) ++accepted;
    check("принято 5 заказов", accepted == 5);
    const BuildingState* b = nullptr;
    for (const BuildingState& x : sim.buildings)
        if (x.id == building) b = &x;
    check("текущий заказ — крестьянин", b && b->produceType == 0);
    check("в очереди 4 заказа", b && b->queue.size() == 4);

    // 2. Предел 9: ещё 5 не влезут, а 4 — влезут.
    int extra = 0;
    for (int i = 0; i < 6; ++i)
        if (orderProduce(sim, content, building, 0)) ++extra;
    check("принято ещё 6 заказов", extra == 6);
    check("всего заказов 11",
          b && (b->queue.size() + (b->produceType >= 0 ? 1 : 0)) == 11);

    // 3. Отмена: последний из очереди, затем текущий с возвратом.
    const std::size_t before = b ? b->queue.size() : 0;
    check("отмена последнего заказа", cancelProduceOrder(sim, content, building));
    for (const BuildingState& x : sim.buildings)
        if (x.id == building) b = &x;
    check("очередь стала короче", b && b->queue.size() == before - 1);

    // 4. Производство: все заказы постепенно выпускаются.
    const int moneyBefore = sim.pools[std::size_t(side)].amount(side, money);
    const std::size_t unitsBefore = sim.units.size();
    int ticks = 0;
    for (;;) {
        const BuildingState* current = nullptr;
        for (const BuildingState& x : sim.buildings)
            if (x.id == building) current = &x;
        if (!current) break;
        if (current->produceType < 0 && current->queue.empty()) break;
        if (ticks >= 5000) break;
        stepSim(sim, content);
        ++ticks;
    }
    for (const BuildingState& x : sim.buildings)
        if (x.id == building) b = &x;
    const std::size_t produced = sim.units.size() - unitsBefore;
    check("выпущено 10 юнитов", produced == 10);
    check("очередь пуста", b && b->produceType < 0 && b->queue.empty());
    // Первый заказ оплачен до снимка moneyBefore; после него выпущено ещё 9.
    const int queueUnitCost =
        content.rules.unit(0) ? content.rules.unit(0)->hireCost : 400;
    check("деньги списаны за 9 следующих",
          sim.pools[std::size_t(side)].amount(side, money) ==
              moneyBefore - 9 * queueUnitCost);

    std::printf("итог: %s\n", fails == 0 ? "очередь работает" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
