// core/sim_triggers — триггеры миссии: реализация.
//
// Перенесено из core/sim.cpp без изменения поведения.
#include "core/sim_internal.h"

namespace br {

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

    const int player = state.playerSide;
    int playerUnits = 0;
    int enemyUnits = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive) continue;
        if (u.owner == player) ++playerUnits;
        else ++enemyUnits;
    }
    int playerBuildings = 0;
    int enemyBuildings = 0;
    int playerHouses = 0;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        const bool mine = info && info->key == "mine";
        if (b.owner == player) {
            ++playerBuildings;
            if (b.buildProgress <= 0 && info &&
                (info->key == "hut" || info->key == "shack"))
                ++playerHouses;
        } else if (!mine) {
            ++enemyBuildings;
        }
    }

    switch (state.endCondition) {
        case EndCondition::WaveActivation:
            // Миссия 113: порционная активация волн. Точный pntACT в
            // текущем AI не восстановлен, но скрипт больше не попадает в
            // default и включает наступление.
            if (!state.waveActivated) {
                state.waveActivated = true;
                state.aiAlert = 1;
                state.events.push_back("волны ИИ активированы");
            }
            break;

        case EndCondition::TimedAssault:
            // Миссия 208: через 3000 тиков (01:00) все силы ИИ идут в атаку.
            if (!state.timedAssault && state.tick >= 3000) {
                state.timedAssault = true;
                state.aiAlert = 1;
                state.events.push_back("ИИ: время штурма");
            }
            break;

        case EndCondition::BossPatch:
            // Миссия 114: пока враг жив, огонь варлока бьёт на 200;
            // после уничтожения врагов возвращается штатный урон.
            if (enemyUnits > 0 || enemyBuildings > 0) {
                if (!state.bossPatched) {
                    state.bossPatched = true;
                    state.events.push_back("патч босса активирован");
                }
            } else if (state.bossPatched) {
                state.bossPatched = false;
                state.events.push_back("патч босса снят");
            }
            break;

        case EndCondition::BuildSevenHouses:
            if (playerHouses >= 7) {
                state.outcome = MissionOutcome::Win;
                state.events.push_back("миссия выполнена: построено семь изб");
            }
            break;

        case EndCondition::CaveExit: {
            // Поражение, если у игрока не осталось ни юнитов, ни зданий:
            // END_1 == 2 в оригинале завершает миссию.
            if (playerUnits == 0 && playerBuildings == 0) {
                state.outcome = MissionOutcome::Lose;
                state.events.push_back(
                    "миссия провалена: армия и база потеряны");
                break;
            }
            // Выход — клетка с тайлом 5; туда должен дойти князь или Гризольда.
            bool heroAlive = false;
            for (const UnitState& u : state.units) {
                if (!u.alive || u.owner != player) continue;
                if (u.type != 22 && u.type != 23) continue;
                heroAlive = true;
                const int cx = u.x / kCellUnits;
                const int cy = u.y / kCellUnits;
                if (content.map.tile(std::uint16_t(cx), std::uint16_t(cy)) == 5) {
                    state.outcome = MissionOutcome::Win;
                    state.events.push_back("миссия выполнена: выход найден");
                    break;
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
            if (state.enemiesAtStart > 0 && enemyUnits == 0 &&
                enemyBuildings == 0) {
                state.outcome = MissionOutcome::Win;
                state.events.push_back("миссия выполнена: враг уничтожен");
            } else if (playerUnits == 0 && playerBuildings == 0) {
                state.outcome = MissionOutcome::Lose;
                state.events.push_back("миссия провалена: армия и база потеряны");
            }
            break;
    }
}

}  // namespace br