// game/queue_tests — проверка очереди найма.
#include "game/queue_tests.h"

#include <cstdio>
#include <string>

#include "core/sim.h"
#include "core/sim_internal.h"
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

    // 5. Нехватка денег на границе очереди не теряет конника и не
    //    останавливает здание навсегда: после оплаты очередь сама
    //    продолжает работу, а HUD больше не врёт про нехватку золота.
    {
        Content qc = content;
        qc.limits.valid = true;
        qc.limits.sides[0].tower = 4;
        qc.limits.sides[1].tower = 4;
        SimState qs = initSim(qc, simSeed + 97731u);
        qs.aiEnabled = 0;
        qs.outcome = MissionOutcome::None;
        qs.units.clear();
        const int qside = qc.mission.human;
        const int horseType = (qside == 0) ? 8 : 17;
        const UnitStats* horseStats = qc.rules.unit(horseType);
        const int cost = horseStats ? horseStats->hireCost : 850;
        const int qmoney = qc.resources.indexOfRole("money");
        ResourcePool& qpool = qs.pools[std::size_t(qside)];
        const int have = qmoney >= 0 ? qpool.amount(qside, qmoney) : 0;
        if (have > 0) {
            const std::pair<int, int> clear[1] = {{qmoney, have}};
            qpool.spend(qside, clear);
        }
        qpool.add(qside, qmoney, cost * 2);
        const BuildingInfo* qhut = nullptr;
        for (const BuildingInfo& bi : qc.rules.buildings)
            if (bi.key == "hut" || bi.key == "shack") {
                qhut = &bi;
                break;
            }
        if (qhut) {
            for (int i = 0; i < 2; ++i) {
                BuildingState h;
                h.id = qs.nextBuildingId++;
                h.type = qhut->id;
                h.owner = qside;
                h.size = qhut->size;
                h.hp = qhut->health;
                h.alive = true;
                h.cx = 5 + i * 3;
                h.cy = 5;
                qs.buildings.push_back(h);
            }
        }
        const BuildingInfo* producerInfo = nullptr;
        const BuildingInfo* stableInfo = nullptr;
        for (const BuildingInfo& bi : qc.rules.buildings) {
            if (bi.key == ((qside == 0) ? "stable" : "pen"))
                stableInfo = &bi;
            for (int produced : bi.produces)
                if (produced == horseType) producerInfo = &bi;
        }
        int producerId = -1;
        for (BuildingState& qb : qs.buildings) {
            if (!qb.alive || qb.owner != qside || qb.buildProgress > 0)
                continue;
            if (producerInfo) {
                qb.type = producerInfo->id;
                qb.size = producerInfo->size;
                qb.produceType = -1;
                qb.produceTicksLeft = 0;
                qb.queue.clear();
                producerId = qb.id;
                break;
            }
        }
        if (stableInfo) {
            BuildingState stable;
            stable.id = qs.nextBuildingId++;
            stable.type = stableInfo->id;
            stable.owner = qside;
            stable.size = stableInfo->size;
            stable.hp = stableInfo->health;
            stable.alive = true;
            stable.buildProgress = 0;
            stable.cx = 9;
            stable.cy = 9;
            qs.buildings.push_back(stable);
        }
        qs.rebuildOccupancy();
        bool acceptedShort = false;
        if (producerId >= 0 && stableInfo) {
            acceptedShort =
                orderProduce(qs, qc, producerId, horseType, nullptr, false);
            const bool acceptedQueued =
                orderProduce(qs, qc, producerId, horseType, nullptr, false);
            acceptedShort = acceptedShort && acceptedQueued;
            // Тратим деньги, зарезервированные под второй заказ.
            const std::pair<int, int> spendRest[1] = {{qmoney, cost}};
            qpool.spend(qside, spendRest);
        }
        check("конник: два заказа приняты, деньги на второй потрачены",
              acceptedShort && producerId >= 0);
        for (int t = 0; t < 180; ++t) updateProduce(qs, qc);
        const BuildingState* qb = qs.findBuilding(producerId);
        check("конник: нехватка денег не удаляет ожидающий заказ",
              qb && qb->produceType < 0 && qb->queue.size() == 1 &&
                  qb->queue.front() == horseType);
        int unitsAfterFirst = 0;
        for (const UnitState& u : qs.units)
            if (u.alive && u.owner == qside && u.type == horseType)
                ++unitsAfterFirst;
        check("конник: первый выпущен, второй ждёт", unitsAfterFirst == 1);
        if (qb) {
            const std::vector<CmdButton> paused =
                buildCommands(qs, qc, {}, producerId, qside);
            check("конник: у приостановленной очереди есть «Отмена»",
                  paused.size() == 6 &&
                      paused.back().kind == CmdKind::Cancel);
        }
        // Денег на следующий заказ и ещё один: очередь должна сама
        // запустить ожидающего конника, а кнопка — снова стать активной.
        qpool.add(qside, qmoney, cost * 2);
        updateProduce(qs, qc);
        qb = qs.findBuilding(producerId);
        check("конник: после пополнения ожидающий заказ запущен сам",
              qb && qb->produceType == horseType && qb->queue.empty());
        bool hireEnabled = false;
        bool noGoldReason = false;
        std::string hireReason;
        const std::vector<CmdButton> resumed =
            buildCommands(qs, qc, {}, producerId, qside);
        for (const CmdButton& cb : resumed) {
            if (cb.kind == CmdKind::Hire && cb.arg == horseType) {
                hireEnabled = cb.enabled && cb.disabledReason.empty();
                noGoldReason =
                    cb.disabledReason.find("золот") != std::string::npos;
                hireReason = cb.disabledReason;
            }
        }
        if (!hireEnabled || noGoldReason)
            std::printf("  конник: кнопка enabled=%d reason='%s'\n",
                        hireEnabled ? 1 : 0, hireReason.c_str());
        check("конник: после возобновления кнопка не жалуется на золото",
              hireEnabled && !noGoldReason);
        for (int t = 0; t < 180; ++t) updateProduce(qs, qc);
        int unitsFinal = 0;
        for (const UnitState& u : qs.units)
            if (u.alive && u.owner == qside && u.type == horseType)
                ++unitsFinal;
        check("конник: оба заказа выпущены без потери и двойной оплаты",
              unitsFinal == 2 &&
                  qpool.amount(qside, qmoney) == cost);
    }

    // 6. Смешанная очередь, перемещение к началу/концу и удаление
    //    ожидающего заказа (текущий production не меняется).
    {
        Content qc = content;
        qc.limits.valid = true;
        qc.limits.sides[0].tower = 4;
        qc.limits.sides[1].tower = 4;
        SimState qs = initSim(qc, simSeed + 97732u);
        qs.aiEnabled = 0;
        qs.outcome = MissionOutcome::None;
        qs.units.clear();
        const int qside = qc.mission.human;
        const int moneyIdx = qc.resources.indexOfRole("money");
        const int woodIdx = qc.resources.indexOfRole("wood");
        ResourcePool& pool = qs.pools[std::size_t(qside)];
        const int have = moneyIdx >= 0 ? pool.amount(qside, moneyIdx) : 0;
        if (have > 0) {
            const std::pair<int, int> clear[1] = {{moneyIdx, have}};
            pool.spend(qside, clear);
        }
        pool.add(qside, moneyIdx, 100000);

        const BuildingInfo* fort = nullptr;
        for (const BuildingInfo& bi : qc.rules.buildings) {
            bool hasSword = false;
            bool hasArcher = false;
            for (int p : bi.produces) {
                if (p == 4) hasSword = true;
                if (p == 3) hasArcher = true;
            }
            if (hasSword && hasArcher) fort = &bi;
        }
        int fortId = -1;
        if (fort) {
            for (BuildingState& b : qs.buildings) {
                if (!b.alive || b.owner != qside || b.buildProgress > 0)
                    continue;
                b.type = fort->id;
                b.size = fort->size;
                b.produceType = -1;
                b.produceTicksLeft = 0;
                b.queue.clear();
                fortId = b.id;
                break;
            }
            const BuildingInfo* sawmill = nullptr;
            for (const BuildingInfo& bi : qc.rules.buildings)
                if (bi.key == "sawmill") sawmill = &bi;
            if (sawmill) {
                BuildingState saw;
                saw.id = qs.nextBuildingId++;
                saw.type = sawmill->id;
                saw.owner = qside;
                saw.size = sawmill->size;
                saw.hp = sawmill->health;
                saw.alive = true;
                saw.cx = 9;
                saw.cy = 9;
                qs.buildings.push_back(saw);
            }
            const BuildingInfo* hut = nullptr;
            for (const BuildingInfo& bi : qc.rules.buildings)
                if (bi.key == "hut" || bi.key == "shack") {
                    hut = &bi;
                    break;
                }
            if (hut) {
                for (int i = 0; i < 8; ++i) {
                    BuildingState h;
                    h.id = qs.nextBuildingId++;
                    h.type = hut->id;
                    h.owner = qside;
                    h.size = hut->size;
                    h.hp = hut->health;
                    h.alive = true;
                    h.cx = 5 + i * 3;
                    h.cy = 5;
                    qs.buildings.push_back(h);
                }
            }
        }
        bool accepted = fortId >= 0;
        if (fortId >= 0) {
            accepted = orderProduce(qs, qc, fortId, 4, nullptr, false) &&
                       orderProduce(qs, qc, fortId, 3, nullptr, false) &&
                       orderProduce(qs, qc, fortId, 4, nullptr, false);
        }
        const BuildingState* fb = qs.findBuilding(fortId);
        check("очередь: смешанные типы добавляются при активном заказе",
              accepted && fb && fb->produceType == 4 &&
                  fb->queue == std::vector<int>({3, 4}));
        bool otherTypeEnabled = false;
        if (fb) {
            const std::vector<CmdButton> cmds =
                buildCommands(qs, qc, {}, fortId, qside);
            for (const CmdButton& cb : cmds) {
                if (cb.kind == CmdKind::Hire && cb.arg == 3)
                    otherTypeEnabled =
                        cb.enabled && cb.disabledReason.empty() &&
                        cb.queued == 1;
            }
        }
        check("HUD: другой тип доступен для добавления в очередь",
              otherTypeEnabled);
        const int moneyAtReorder = pool.amount(qside, moneyIdx);
        bool reordered = false;
        if (fb) {
            const bool front =
                moveQueuedProduceToFront(qs, fortId, 1);
            fb = qs.findBuilding(fortId);
            const bool frontOk =
                fb && fb->queue == std::vector<int>({4, 3});
            const bool back = moveQueuedProduceToEnd(qs, fortId, 0);
            fb = qs.findBuilding(fortId);
            const bool backOk =
                fb && fb->queue == std::vector<int>({3, 4});
            const bool badIndex =
                !moveQueuedProduceToEnd(qs, fortId, 99) &&
                !moveQueuedProduceToFront(qs, fortId, -1);
            fb = qs.findBuilding(fortId);
            const bool afterBad =
                fb && fb->queue == std::vector<int>({3, 4});
            const bool removed =
                removeQueuedProduceAt(qs, fortId, 0);
            fb = qs.findBuilding(fortId);
            const bool removedOk =
                removed && fb && fb->queue == std::vector<int>({4});
            const bool badRemove =
                !removeQueuedProduceAt(qs, fortId, 5);
            fb = qs.findBuilding(fortId);
            reordered = front && frontOk && back && backOk && badIndex &&
                        afterBad && removedOk && badRemove &&
                        fb && fb->produceType == 4 &&
                        pool.amount(qside, moneyIdx) == moneyAtReorder;
        }
        check("очередь: ← в начало, → в конец, × удалить, активный не меняется",
              reordered);

        // 6a. Отмена ожидающего заказа не меняет ресурсы: он ещё не оплачен.
        const int moneyBeforeQueueCancel = pool.amount(qside, moneyIdx);
        const int woodBeforeQueueCancel =
            woodIdx >= 0 ? pool.amount(qside, woodIdx) : 0;
        const bool queueCanceled =
            cancelProduceOrder(qs, qc, fortId);
        fb = qs.findBuilding(fortId);
        const bool queueCancelResourcesOk =
            queueCanceled && fb && fb->queue.empty() &&
            fb->produceType == 4 &&
            pool.amount(qside, moneyIdx) == moneyBeforeQueueCancel &&
            (woodIdx < 0 ||
             pool.amount(qside, woodIdx) == woodBeforeQueueCancel);
        check("очередь: отмена ожидающего заказа не меняет ресурсы",
              queueCancelResourcesOk);

        // 6b. Отмена текущего (оплаченного) заказа возвращает деньги полностью.
        const UnitStats* activeStats =
            fb ? qc.rules.unit(fb->produceType) : nullptr;
        const int activeCost = activeStats ? activeStats->hireCost : 0;
        const bool activeCanceled =
            cancelProduceOrder(qs, qc, fortId);
        fb = qs.findBuilding(fortId);
        const bool activeRefundOk =
            activeCanceled && fb && fb->produceType < 0 &&
            fb->produceTicksLeft == 0 &&
            pool.amount(qside, moneyIdx) ==
                moneyBeforeQueueCancel + activeCost &&
            (woodIdx < 0 ||
             pool.amount(qside, woodIdx) == woodBeforeQueueCancel);
        check("найм: отмена текущего заказа возвращает деньги полностью",
              activeRefundOk);

        // 6c. Повторная отмена не возвращает те же деньги ещё раз.
        const bool secondCancel =
            cancelProduceOrder(qs, qc, fortId);
        const bool noDoubleRefund =
            !secondCancel &&
            pool.amount(qside, moneyIdx) ==
                moneyBeforeQueueCancel + activeCost;
        check("найм: повторная отмена не возвращает деньги дважды",
              noDoubleRefund);

        // 6d. Заказ с лесной стоимостью возвращает и деньги, и лес.
        const int archerType = (qside == 0) ? 3 : 12;
        const UnitStats* archerStats = qc.rules.unit(archerType);
        pool.add(qside, moneyIdx, 100000);
        const int moneyBeforeArcher = pool.amount(qside, moneyIdx);
        const int woodBeforeArcher =
            woodIdx >= 0 ? pool.amount(qside, woodIdx) : 0;
        const bool archerStarted =
            orderProduce(qs, qc, fortId, archerType, nullptr, false);
        fb = qs.findBuilding(fortId);
        const bool archerCharged =
            archerStarted && fb && fb->produceType == archerType &&
            archerStats &&
            pool.amount(qside, moneyIdx) ==
                moneyBeforeArcher - archerStats->hireCost &&
            (woodIdx < 0 ||
             pool.amount(qside, woodIdx) ==
                 woodBeforeArcher - archerStats->hireWood);
        const bool archerCanceled =
            cancelProduceOrder(qs, qc, fortId);
        fb = qs.findBuilding(fortId);
        const bool archerRefunded =
            archerCanceled && fb && fb->produceType < 0 &&
            pool.amount(qside, moneyIdx) == moneyBeforeArcher &&
            (woodIdx < 0 ||
             pool.amount(qside, woodIdx) == woodBeforeArcher);
        check("найм: отмена возвращает полную стоимость в деньгах и лесе",
              archerCharged && archerRefunded);
    }

    std::printf("итог: %s\n", fails == 0 ? "очередь работает" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
