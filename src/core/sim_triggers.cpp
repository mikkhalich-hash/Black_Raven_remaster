// core/sim_triggers — триггеры миссии: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
#include "core/sim_internal.h"

#include <algorithm>
#include <vector>

namespace br {

namespace {

// Приоритет юнитов в поэтапном штурме миссии 208: сначала обычные
// бойцы, затем маги/священники, затем катапульты, затем все остальные
// (князь, рабочие, существа). Меньшее значение выходит раньше.
int timedAssaultTier(int type) {
    switch (type) {
        case 3: case 4: case 8:
        case 12: case 13: case 17:
            return 0;
        case 5: case 6: case 14: case 15:
            return 1;
        case 7: case 16:
            return 2;
        default:
            return 3;
    }
}

bool alreadyInAssault(const UnitState& u) {
    const int role = int(u.aiRole);
    return role == int(AiRole::Attacker) || (role >= 12 && role <= 17);
}

// Выпускает до kTimedAssaultBatchSize ещё не атакующих юнитов ИИ.
// Роли и отмена добычи те же, что были у прежнего массового штурма.
void releaseTimedAssaultBatch(SimState& state) {
    std::vector<std::size_t> chosen;
    for (int tier = 0; tier < 4 &&
                       int(chosen.size()) < SimState::kTimedAssaultBatchSize;
         ++tier) {
        for (std::size_t i = 0; i < state.units.size() &&
                                int(chosen.size()) <
                                    SimState::kTimedAssaultBatchSize;
             ++i) {
            const UnitState& u = state.units[i];
            if (!u.alive || u.owner == state.playerSide ||
                alreadyInAssault(u) || timedAssaultTier(u.type) != tier)
                continue;
            chosen.push_back(i);
        }
    }
    for (std::size_t i : chosen) {
        UnitState& u = state.units[i];
        if (u.harvestX >= 0) cancelHarvest(state, u.id);
        if (u.type == 5 || u.type == 14)
            u.aiRole = AiRole::ClericAttack;
        else if (u.type == 6 || u.type == 15)
            u.aiRole = AiRole::WizardAttack;
        else
            u.aiRole = AiRole::Attacker;
        // Принудительный штурм снимает паузу после трусливого отхода.
        u.aiHoldTicks = 0;
    }
}

}  // namespace

// Проверяет триггеры миссии. Подробное описание — в sim.h.
void checkTriggers(SimState& state) {
    if (state.outcome != MissionOutcome::None) return;

    for (Trigger& t : state.triggers) {
        if (t.fired) continue;

        bool ok = false;
        switch (t.when) {
            case TriggerWhen::Time:
                ok = state.tick >= t.ticks;
                break;

            case TriggerWhen::ZoneEntered:
            case TriggerWhen::UnitsInZone: {
                const Zone* zone = nullptr;
                for (const Zone& z : state.zones)
                    if (z.id == t.zone) zone = &z;
                if (!zone) break;

                int inside = 0;
                for (const UnitState& u : state.units) {
                    if (!u.alive) continue;
                    if (t.side >= 0 && u.owner != t.side) continue;
                    if (!zone->contains(u.x / kCellUnits, u.y / kCellUnits))
                        continue;
                    ++inside;
                }
                const int need = (t.when == TriggerWhen::ZoneEntered)
                                     ? 1
                                     : (t.count > 0 ? t.count : 1);
                ok = inside >= need;
                break;
            }

            default:
                break;
        }

        if (!ok) continue;
        t.fired = true;

        const std::string label = t.name.empty() ? ("триггер " + std::to_string(t.id))
                                                 : t.name;
        switch (t.then) {
            case TriggerThen::Win:
                state.outcome = MissionOutcome::Win;
                state.events.push_back("миссия выполнена: " + label);
                break;
            case TriggerThen::Lose:
                state.outcome = MissionOutcome::Lose;
                state.events.push_back("миссия провалена: " + label);
                break;
            case TriggerThen::Message:
                state.events.push_back(t.text.empty() ? label : t.text);
                break;
            default:
                break;
        }
    }
}

// Условие конца миссии из JSON-уровня.
//
// Логика:
//   * Standard — победа, когда уничтожены все враги, бывшие на старте;
//     поражение — когда у игрока не осталось ни юнитов, ни зданий;
//   * BuildSevenHouses — семь готовых изб игрока (миссия 1);
//   * CaveExit — князь/Гризольда игрока стоит на тайле 5 (выход);
//   * WaveActivation/TimedAssault — как Standard (волны ведёт ИИ).
void checkLevelEnd(SimState& state, const Content& content) {
    if (!state.aiEnabled || state.outcome != MissionOutcome::None) return;

    // В демо-битве меню нет стороны игрока: осада идёт без поражения.
    if (state.playerSide < 0) return;

    // На обычной .brmap с собственными триггерами не вмешиваемся.
    if (!content.levelFile.fromJson &&
        state.endCondition == EndCondition::Standard &&
        !state.triggers.empty())
        return;

    const int player = state.playerSide;
    int playerUnits = 0;
    int enemyUnits = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive) continue;
        if (u.owner == player) ++playerUnits;
        else if (u.owner != 2) ++enemyUnits;
    }
    int playerBuildings = 0;
    int enemyBuildings = 0;
    int playerHouses = 0;
    bool playerProducing = false;
    bool hasWorkerProducer = false;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        const bool mine = info && info->key == "mine";
        if (b.owner == player) {
            ++playerBuildings;
            if (b.produceType >= 0 || !b.queue.empty())
                playerProducing = true;
            if (b.buildProgress <= 0 && info &&
                (info->key == "main" || info->key == "main_kungi"))
                hasWorkerProducer = true;
            if (b.buildProgress <= 0 && info &&
                (info->key == "hut" || info->key == "shack"))
                ++playerHouses;
        } else if (!mine) {
            ++enemyBuildings;
        }
    }

    const int workerType = (player == 0) ? 0 : 9;
    const UnitStats* workerSt = content.rules.unit(workerType);
    const int workerCost =
        (workerSt && workerSt->hireCost > 0) ? workerSt->hireCost : 400;
    const int moneyIdx = content.resources.moneyIndex;
    const int playerMoney =
        (moneyIdx >= 0 && std::size_t(player) < state.pools.size())
            ? state.pools[std::size_t(player)].amount(player, moneyIdx)
            : 0;
    const bool softlocked =
        (state.tick > 0 && playerUnits == 0 && !playerProducing &&
         (!hasWorkerProducer || playerMoney < workerCost));
    const bool playerDefeated =
        (playerUnits == 0 && playerBuildings == 0) || softlocked;

    auto checkStandardEnd = [&]() {
        if (state.enemiesAtStart > 0 && enemyUnits == 0 &&
            enemyBuildings == 0) {
            state.outcome = MissionOutcome::Win;
            state.events.push_back("миссия выполнена: враг уничтожен");
        } else if (playerDefeated) {
            state.outcome = MissionOutcome::Lose;
            state.events.push_back(
                softlocked
                    ? "миссия провалена: не осталось войск и средств для найма"
                    : "миссия провалена: армия и база потеряны");
        }
    };

    switch (state.endCondition) {
        case EndCondition::WaveActivation: {
            // Миссия 113 (W~113.A80): при pntDEL == 5 (5 * 8 = 40 игровых
            // тиков до волны) активируются следующие 16 юнитов ИИ.
            if (state.waveActivationOffset < 48 &&
                state.ai[state.aiSide()].waveTimer == 40) {
                int aiIndex = 0;
                int activated = 0;
                for (UnitState& u : state.units) {
                    if (u.owner == player) continue;
                    if (aiIndex >= state.waveActivationOffset &&
                        aiIndex < state.waveActivationOffset + 16) {
                        if (u.alive) {
                            if (u.harvestX >= 0) cancelHarvest(state, u.id);
                            u.aiRole = (u.type == 7 || u.type == 16)
                                           ? AiRole::Attacker
                                           : AiRole::WaveRecruit;
                            ++activated;
                        }
                    }
                    ++aiIndex;
                }
                state.waveActivationOffset += 16;
                state.waveActivated = true;
                if (activated > 0) {
                    state.events.push_back(
                        "ИИ: активирована группа из " +
                        std::to_string(activated) + " юнитов");
                }
            }
            checkStandardEnd();
            break;
        }

        case EndCondition::TimedAssault: {
            // Миссия 208: осознанное отступление от оригинала — штурм
            // начинается в 03:00 и идёт партиями по 5 юнитов каждые 15 с.
            // Без общего ai.alert, иначе тревога снова подняла бы всю армию.
            bool releaseBatch = false;
            if (!state.timedAssault &&
                state.tick >= SimState::kTimedAssaultStartTick) {
                state.timedAssault = true;
                state.events.push_back("ИИ: время штурма");
                releaseBatch = true;
            }
            if (state.timedAssault &&
                state.tick >= SimState::kTimedAssaultStartTick &&
                (state.tick - SimState::kTimedAssaultStartTick) %
                        SimState::kTimedAssaultIntervalTicks == 0)
                releaseBatch = true;
            if (releaseBatch) releaseTimedAssaultBatch(state);
            checkStandardEnd();
            break;
        }

        case EndCondition::BossPatch:
            // Миссия 114 (W~114.A80): пока враг жив, огонь варлока бьёт на 200;
            // после уничтожения всех врагов патч снимается и миссия выиграна.
            if (enemyUnits > 0 || enemyBuildings > 0) {
                if (!state.bossPatched) {
                    state.bossPatched = true;
                    state.events.push_back("патч босса активирован");
                }
            } else {
                if (state.bossPatched) {
                    state.bossPatched = false;
                    state.events.push_back("патч босса снят");
                }
                if (state.enemiesAtStart > 0) {
                    state.outcome = MissionOutcome::Win;
                    state.events.push_back("миссия выполнена: Талабрук повержен");
                }
            }
            if (state.outcome == MissionOutcome::None && playerDefeated) {
                state.outcome = MissionOutcome::Lose;
                state.events.push_back(
                    softlocked
                        ? "миссия провалена: не осталось войск и средств для найма"
                        : "миссия провалена: армия и база потеряны");
            }
            break;

        case EndCondition::BuildSevenHouses:
            if (playerHouses >= 7) {
                state.outcome = MissionOutcome::Win;
                state.events.push_back("миссия выполнена: построено семь изб");
            } else if (playerDefeated) {
                state.outcome = MissionOutcome::Lose;
                state.events.push_back(
                    softlocked
                        ? "миссия провалена: не осталось войск и средств для найма"
                        : "миссия провалена: армия и база потеряны");
            }
            break;

        case EndCondition::CaveExit: {
            if (playerDefeated) {
                state.outcome = MissionOutcome::Lose;
                state.events.push_back(
                    softlocked
                        ? "миссия провалена: не осталось войск и средств для найма"
                        : "миссия провалена: армия и база потеряны");
                break;
            }
            // Выход — клетка из роли cave_exit; туда должен дойти герой.
            bool heroAlive = false;
            for (const UnitState& u : state.units) {
                if (!u.alive || u.owner != player) continue;
                const UnitSprite* sp = content.catalog.byId(u.type);
                // Роль hero из данных; 22/23 — совместимость со старыми наборами.
                const bool isHero = (sp && sp->role == "hero") ||
                                    u.type == 22 || u.type == 23;
                if (!isHero) continue;
                heroAlive = true;
                const int cx = u.x / kCellUnits;
                const int cy = u.y / kCellUnits;
                if (cx >= 0 && cy >= 0 && cx < int(content.map.width) &&
                    cy < int(content.map.height)) {
                    const int tile = int(content.map.tile(
                        std::uint16_t(cx), std::uint16_t(cy)));
                    const std::vector<int>& exits = content.tileRoles.caveExit;
                    if (std::find(exits.begin(), exits.end(), tile) !=
                        exits.end()) {
                        state.outcome = MissionOutcome::Win;
                        state.events.push_back(
                            "миссия выполнена: выход найден");
                        break;
                    }
                }
            }
            if (heroAlive) state.caveHeroSeen = true;
            if (state.caveHeroSeen && !heroAlive) {
                state.outcome = MissionOutcome::Lose;
                state.events.push_back(
                    "миссия провалена: сопровождаемый герой погиб");
            }
            break;
        }

        default:
            checkStandardEnd();
            break;
    }
}

}  // namespace br
