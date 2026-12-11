// core/sim_ai — тактический и стратегический ИИ: реализация.
#include "core/sim_ai.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "core/rules.h"
#include "core/sim_internal.h"

namespace br {

namespace {

std::string roleOf(const Content& content, int type) {
    const UnitSprite* sp = content.catalog.byId(type);
    return sp ? sp->role : std::string();
}

bool isMilitary(const Content& content, const UnitState& u) {
    const std::string role = roleOf(content, u.type);
    if (role == "worker" || role == "hero") return false;
    const UnitStats* st = content.rules.unit(u.type);
    return st && (st->attack > 0 || st->attackType != "none");
}

int chebyshev(int x0, int y0, int x1, int y1) {
    const int dx = std::abs(x0 - x1);
    const int dy = std::abs(y0 - y1);
    return dx > dy ? dx : dy;
}

int nearestEnemyUnit(const SimState& state, int side, int cx, int cy,
                     int maxDist) {
    int best = -1;
    for (int r = 0; r <= maxDist; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (r > 0 && std::abs(dx) != r && std::abs(dy) != r) continue;
                const int nx = cx + dx;
                const int ny = cy + dy;
                for (int idx = state.firstUnitAtCell(nx, ny); idx >= 0;
                     idx = state.nextUnitInCell(idx)) {
                    const UnitState& u = state.units[std::size_t(idx)];
                    if (!u.alive || u.owner == side) continue;
                    if (u.x / kCellUnits != nx || u.y / kCellUnits != ny)
                        continue;
                    if (best < 0 || u.id < best) best = u.id;
                }
            }
        }
        if (best >= 0) return best;
    }
    return best;
}

// Выбор новой общей цели волны (selTAR).
//
// Отступление от оригинала (решение ремастера, НЕ менять на обратное):
// в оригинале сначала проверялись здания игрока, затем юниты. Здесь
// приоритет сознательно обратный: сначала живые юниты игрока, и только
// когда их не осталось — здания. Это не даёт ИИ игнорировать армию.
void selectGlobalTarget(SimState& state, const Content& content, int aiSide) {
    if (state.aiTargetUnitId >= 0) {
        const UnitState* u = state.findUnit(state.aiTargetUnitId);
        if (!u || !u->alive) state.aiTargetUnitId = -1;
    }
    if (state.aiTargetBuildingId >= 0) {
        const BuildingState* b = state.findBuilding(state.aiTargetBuildingId);
        if (!b || !b->alive) state.aiTargetBuildingId = -1;
    }
    if (state.aiTargetUnitId >= 0 || state.aiTargetBuildingId >= 0) return;

    std::vector<int> enemyUnits;
    for (const UnitState& u : state.units)
        if (u.alive && u.owner != aiSide) enemyUnits.push_back(u.id);
    if (!enemyUnits.empty()) {
        state.aiTargetUnitId =
            enemyUnits[std::size_t(randomBelow(state, int(enemyUnits.size())))];
        return;
    }

    std::vector<int> enemyBuildings;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner == aiSide) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && info->key == "mine") continue;
        enemyBuildings.push_back(b.id);
    }
    if (!enemyBuildings.empty()) {
        state.aiTargetBuildingId = enemyBuildings[std::size_t(randomBelow(
            state, int(enemyBuildings.size())))];
    }
}

// Магия ИИ: лечение, баффы, призывы и боевые заклинания по ролям 10..17.
bool runAiMageLogic(SimState& state, const Content& content, UnitState& u) {
    const int side = u.owner & 1;
    const bool limitsOk = content.limits.valid;
    const SideLimits& lim = content.limits.sides[side];
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;

    const int threat = nearestEnemyUnit(state, u.owner, ux, uy, 9);
    const int fleeRoll = state.aiDifficult ? 2 : 8;
    if (threat >= 0 && randomBelow(state, fleeRoll) == 0) {
        const int rx = (u.homeX >= 0) ? u.homeX : state.aiRallyX;
        const int ry = (u.homeY >= 0) ? u.homeY : state.aiRallyY;
        if (rx >= 0 && ry >= 0) {
            orderMove(state, u.id, rx, ry);
            return true;
        }
    }

    if (isPriestUnit(content, u.type)) {
        if ((!limitsOk || lim.maxCleric >= 3) && int(u.aiRole) >= 14 &&
            u.mana >= 239) {
            if (u.type == 5) {
                for (const UnitState& ally : state.units) {
                    if (!ally.alive || ally.owner != u.owner ||
                        ally.auraTicks > 0)
                        continue;
                    if (chebyshev(ux, uy, ally.x / kCellUnits,
                                  ally.y / kCellUnits) <= 8) {
                        if (orderSpell(state, content, u.id, 18, ally.id, 0, 0))
                            return true;
                    }
                }
            } else if (orderSpell(state, content, u.id, 19, -1, ux, uy)) {
                return true;
            }
        }
        if (u.mana >= 60) {
            for (const UnitState& ally : state.units) {
                if (!ally.alive || ally.owner != u.owner) continue;
                const UnitStats* st = content.rules.unit(ally.type);
                if (!st || ally.hp >= st->health - 15) continue;
                if (chebyshev(ux, uy, ally.x / kCellUnits,
                              ally.y / kCellUnits) > 8)
                    continue;
                if (u.type == 5 &&
                    orderSpell(state, content, u.id, 16, ally.id, 0, 0))
                    return true;
                if (u.type == 14 && u.mana >= 239 &&
                    orderSpell(state, content, u.id, 21, ally.id, 0, 0))
                    return true;
            }
        }
        return false;
    }

    if (isWizardUnit(content, u.type)) {
        const int foeId = nearestEnemyUnit(state, u.owner, ux, uy, 8);
        int fx = ux;
        int fy = uy;
        if (foeId >= 0) {
            if (const UnitState* f = state.findUnit(foeId)) {
                fx = f->x / kCellUnits;
                fy = f->y / kCellUnits;
            }
        }

        if ((!limitsOk || lim.maxWizard >= 3) &&
            (u.aiRole == AiRole::WizardGuard || int(u.aiRole) >= 17) &&
            u.mana >= 239) {
            const int spell = (u.type == 6) ? 12 : 15;
            if (orderSpell(state, content, u.id, spell, -1, ux, uy))
                return true;
        }
        if ((!limitsOk || lim.maxWizard >= 2) && int(u.aiRole) >= 16 &&
            foeId >= 0 && u.mana >= 120) {
            const int spell = (u.type == 6) ? 11 : 14;
            if (orderSpell(state, content, u.id, spell, -1, fx, fy))
                return true;
        }
        if (u.mana >= 60 && (foeId >= 0 || u.mana >= 230)) {
            const int spell = (u.type == 6) ? 10 : 13;
            if (orderSpell(state, content, u.id, spell, -1, ux, uy))
                return true;
        }
    }
    return false;
}

// kINTEL: поведение простаивающего юнита ИИ согласно его роли.
void updateAiRoles(SimState& state, const Content& content, int side) {
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        UnitState& u = state.units[i];
        if (!u.alive || u.owner != side || u.action != UnitAction::Idle ||
            u.targetId >= 0 || u.targetBuildingId >= 0)
            continue;

        const int cx = u.x / kCellUnits;
        const int cy = u.y / kCellUnits;

        switch (u.aiRole) {
            case AiRole::Guard:
                if (u.homeX >= 0 && chebyshev(cx, cy, u.homeX, u.homeY) > 1)
                    orderMove(state, u.id, u.homeX, u.homeY);
                break;

            case AiRole::WaveRecruit:
                if (state.aiRallyX >= 0 &&
                    chebyshev(cx, cy, state.aiRallyX, state.aiRallyY) > 2)
                    orderMove(state, u.id, state.aiRallyX, state.aiRallyY);
                break;

            case AiRole::Attacker:
                selectGlobalTarget(state, content, side);
                if (state.aiTargetUnitId >= 0)
                    orderAttack(state, u.id, state.aiTargetUnitId);
                else if (state.aiTargetBuildingId >= 0)
                    orderAttackBuilding(state, u.id,
                                        state.aiTargetBuildingId);
                break;

            case AiRole::Lumberjack:
                if (u.harvestX < 0) orderHarvest(state, content, u.id, false);
                break;

            case AiRole::Miner:
                if (u.harvestX < 0) {
                    if (!orderHarvest(state, content, u.id, true)) {
                        u.aiRole = AiRole::Lumberjack;
                        orderHarvest(state, content, u.id, false);
                    }
                }
                break;

            case AiRole::Builder:
                if (u.repairBuildingId < 0) u.aiRole = AiRole::Lumberjack;
                break;

            case AiRole::ClericGuard:
            case AiRole::WizardGuard:
                if (!runAiMageLogic(state, content, u)) {
                    if (u.homeX >= 0 &&
                        chebyshev(cx, cy, u.homeX, u.homeY) > 1)
                        orderMove(state, u.id, u.homeX, u.homeY);
                }
                break;

            default:
                if (!runAiMageLogic(state, content, u)) {
                    selectGlobalTarget(state, content, side);
                    if (state.aiTargetUnitId >= 0)
                        orderAttack(state, u.id, state.aiTargetUnitId);
                    else if (state.aiTargetBuildingId >= 0)
                        orderAttackBuilding(state, u.id,
                                            state.aiTargetBuildingId);
                }
                break;
        }
    }
}

int rollWaveUnitType(SimState& state, int side) {
    const int roll = randomBelow(state, 256);
    if (roll < 81) return (side == 0) ? 8 : 17;
    if (roll < 151) return (side == 0) ? 3 : 12;
    if (roll < 201) return (side == 0) ? 4 : 13;
    if (roll < 226) return (side == 0) ? 6 : 15;
    if (roll < 246) return (side == 0) ? 5 : 14;
    return (side == 0) ? 7 : 16;
}

// pntACT: сбор отряда у точки сбора и отправка в атаку.
void updateAiWaves(SimState& state, const Content& content, int side) {
    if (state.aiWaveTimer > 0) return;

    if (state.aiWaveRemaining <= 0) {
        std::vector<const BuildingState*> myBuildings;
        for (const BuildingState& b : state.buildings)
            if (b.alive && b.owner == side && b.buildProgress == 0)
                myBuildings.push_back(&b);
        if (myBuildings.empty()) return;

        const BuildingState* rallyBld = myBuildings[std::size_t(
            randomBelow(state, int(myBuildings.size())))];
        state.aiRallyX = rallyBld->cx;
        state.aiRallyY = rallyBld->cy + rallyBld->size / 2 + 1;

        const int levMax = (content.limits.valid && content.limits.levMax > 0)
                               ? content.limits.levMax
                               : 4;
        // UP_DIF (Глава 08 §7): на высокой сложности размер волны +1.
        int effectiveLevMax = levMax;
        if (state.aiDifficult) ++effectiveLevMax;
        int waveSize = 1;
        if (effectiveLevMax >= 2) {
            for (int i = 0; i < effectiveLevMax - 1; ++i)
                if (randomBelow(state, 2) == 0) ++waveSize;
        } else {
            waveSize = effectiveLevMax;
        }
        state.aiWaveRemaining = waveSize;
        state.aiWaveUnitType =
            (randomBelow(state, 256) >= 201) ? rollWaveUnitType(state, side)
                                             : -1;
    }

    if (state.aiWaveRemaining > 0) {
        const int desiredType = (state.aiWaveUnitType >= 0)
                                    ? state.aiWaveUnitType
                                    : rollWaveUnitType(state, side);
        bool recruited = false;
        if (isMageUnit(content, desiredType)) {
            for (UnitState& u : state.units) {
                if (u.alive && u.owner == side && u.type == desiredType &&
                    (u.aiRole == AiRole::ClericGuard ||
                     u.aiRole == AiRole::WizardGuard)) {
                    u.aiRole = AiRole::WaveRecruit;
                    recruited = true;
                    break;
                }
            }
        }
        if (!recruited) {
            for (BuildingState& b : state.buildings) {
                if (!b.alive || b.owner != side || b.buildProgress > 0)
                    continue;
                if (b.produceType >= 0) continue;
                const BuildingInfo* info = content.rules.building(b.type);
                if (!info) continue;
                bool canMake = false;
                for (int t : info->produces)
                    if (t == desiredType) canMake = true;
                if (!canMake) continue;

                // ИИ собирает волну без списания ресурсов (NEWHER).
                const UnitStats* st = content.rules.unit(desiredType);
                b.produceType = desiredType;
                b.produceTicksLeft =
                    (st && st->hireTicks > 0) ? st->hireTicks : 100;
                state.aiWaveTimer = b.produceTicksLeft;
                recruited = true;
                break;
            }
        }
        if (!recruited) state.aiWaveTimer = 16;
        --state.aiWaveRemaining;

        if (state.aiWaveRemaining <= 0) {
            int waveCount = 0;
            for (UnitState& u : state.units) {
                if (!u.alive || u.owner != side) continue;
                if (u.aiRole == AiRole::WaveRecruit ||
                    isSiegeUnit(content, u.type)) {
                    if (isPriestUnit(content, u.type)) {
                        const int r = randomBelow(state, 4);
                        u.aiRole = (r == 0) ? AiRole::ClericAttack
                                            : AiRole(12 + (r % 3));
                    } else if (isWizardUnit(content, u.type)) {
                        const int r = randomBelow(state, 4);
                        u.aiRole = (r == 0) ? AiRole::WizardAttack
                                            : AiRole(15 + (r % 3));
                    } else {
                        u.aiRole = AiRole::Attacker;
                    }
                    ++waveCount;
                }
            }
            // levTYP == 2: до 10 случайных попыток отправить в атаку
            // дополнительных живых юнитов ИИ.
            if (content.limits.valid && content.limits.levTyp == 2 &&
                !state.units.empty()) {
                for (int attempt = 0; attempt < 10; ++attempt) {
                    const std::size_t idx =
                        std::size_t(randomBelow(state, int(state.units.size())));
                    UnitState& extra = state.units[idx];
                    if (!extra.alive || extra.owner != side) continue;
                    if (roleOf(content, extra.type) == "worker" ||
                        roleOf(content, extra.type) == "hero")
                        continue;
                    if (extra.aiRole == AiRole::Guard) {
                        extra.aiRole = AiRole::Attacker;
                        ++waveCount;
                    }
                }
            }

            const int baseDelay =
                (content.limits.valid && content.limits.levDel > 0)
                    ? content.limits.levDel
                    : 150;
            // UP_DIF (Глава 08 §7): на высокой сложности пауза (x>>1)+(x>>2).
            int delay = baseDelay;
            if (state.aiDifficult) delay = (delay >> 1) + (delay >> 2);
            state.aiWaveTimer = (delay + randomBelow(state, 32)) * 8;
            if (waveCount > 0) {
                state.events.push_back(
                    "ИИ: волна из " + std::to_string(waveCount) +
                    " юнитов пошла в атаку");
            }
        }
    }
}

// REpeon + REMONT: восполнение рабочих и бесплатный ремонт зданий.
void updateAiMaintenance(SimState& state, const Content& content, int side) {
    int workers = 0;
    const int workerType = (side == 0) ? 0 : 9;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (roleOf(content, u.type) == "worker") {
            ++workers;
            if (u.aiRole != AiRole::Lumberjack &&
                u.aiRole != AiRole::Miner && u.aiRole != AiRole::Builder)
                u.aiRole = (workers % 2 == 1) ? AiRole::Miner
                                               : AiRole::Lumberjack;
        }
    }
    const int targetWorkers =
        (content.limits.valid && content.limits.peonW > 0)
            ? content.limits.peonW
            : 3;
    if (workers < targetWorkers) {
        for (BuildingState& b : state.buildings) {
            if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
            if (b.produceType >= 0) continue;
            const BuildingInfo* info = content.rules.building(b.type);
            if (info && (info->key == "main" ||
                         info->key == "main_kungi")) {
                b.produceType = workerType;
                b.produceTicksLeft = 100;
                break;
            }
        }
    }

    for (BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (!info || info->key == "mine" || b.hp >= info->health) continue;
        bool busy = false;
        for (const UnitState& u : state.units)
            if (u.alive && u.owner == side && u.repairBuildingId == b.id)
                busy = true;
        if (busy) continue;
        for (UnitState& u : state.units) {
            if (!u.alive || u.owner != side || u.repairBuildingId >= 0)
                continue;
            if (roleOf(content, u.type) != "worker") continue;
            u.aiRole = AiRole::Builder;
            if (orderRepair(state, content, u.id, b.id)) break;
        }
    }
}

}  // namespace

void triggerHelpMe(SimState& state, int side, int cx, int cy, int byId,
                   int radius) {
    if (!state.aiEnabled || side == state.playerSide) return;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.id == byId) continue;
        const int dist = chebyshev(u.x / kCellUnits, u.y / kCellUnits, cx, cy);
        if (dist > radius) continue;
        if (u.aiRole == AiRole::Lumberjack || u.aiRole == AiRole::Miner ||
            u.aiRole == AiRole::ClericGuard ||
            u.aiRole == AiRole::WizardGuard) {
            orderStop(state, u.id);
            continue;
        }
        if (u.targetId < 0 && u.targetBuildingId < 0 &&
            orderAttack(state, u.id, byId)) {
            if (u.aiRole == AiRole::Guard && u.homeX >= 0) {
                for (UnitState& sub : state.units) {
                    if (sub.alive && sub.owner == side &&
                        sub.type == u.type &&
                        sub.aiRole == AiRole::WaveRecruit) {
                        sub.aiRole = AiRole::Guard;
                        sub.homeX = u.homeX;
                        sub.homeY = u.homeY;
                        break;
                    }
                }
            }
            u.aiRole = AiRole::Attacker;
            u.homeX = -1;
            u.homeY = -1;
        }
    }
}

void updateAiUpgrades(SimState& state, const Content& content, int side) {
    // TIMER / UP_TIM (Глава 08 §3): раз в 256 тиков при LEVEL + TIC_UP >= 53
    // технологии ИИ растут до уровня 2.
    ++state.aiUpgradeCounter;
    const int levelNum = content.limits.valid ? content.limits.level : 1;
    if (levelNum + state.aiUpgradeCounter < 53) return;
    state.aiUpgradeCounter = 0;

    SideResearch& rs = state.research[side & 1];
    if (rs.archer < 2) ++rs.archer;
    if (rs.blade < 2) ++rs.blade;
    if (rs.shield < 2) ++rs.shield;
    if (rs.horse < 2) ++rs.horse;
}

void triggerAiRetreat(SimState& state, int side, int cx, int cy) {
    if (!state.aiEnabled || side == state.playerSide) return;
    const int chance = state.aiDifficult ? 16 : 32;
    if (randomBelow(state, chance) != 0) return;

    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (chebyshev(u.x / kCellUnits, u.y / kCellUnits, cx, cy) >= 9)
            continue;
        if (u.aiRole == AiRole::Guard && u.homeX >= 0) {
            orderMove(state, u.id, u.homeX, u.homeY);
        } else if (int(u.aiRole) < 6 && state.aiRallyX >= 0 &&
                   state.aiRallyY >= 0) {
            orderMove(state, u.id, state.aiRallyX, state.aiRallyY);
        }
    }
}

void updateAI(SimState& state, const Content& content) {
    if (!state.aiEnabled || state.outcome != MissionOutcome::None) return;
    if (state.aiWaveTimer > 0) --state.aiWaveTimer;

    // Спасение нейтральных/пленных (owner == 2): при приближении юнита
    // игрока на расстояние <= 2 клеток воин переходит под его контроль.
    if (state.playerSide >= 0) {
        for (UnitState& neutral : state.units) {
            if (!neutral.alive || neutral.owner != 2 || neutral.inside)
                continue;
            const int nx = neutral.x / kCellUnits;
            const int ny = neutral.y / kCellUnits;
            bool rescued = false;
            for (const UnitState& p : state.units) {
                if (!p.alive || p.owner != state.playerSide || p.inside)
                    continue;
                if (chebyshev(nx, ny, p.x / kCellUnits,
                              p.y / kCellUnits) <= 2) {
                    rescued = true;
                    break;
                }
            }
            if (rescued) {
                neutral.owner = state.playerSide;
                neutral.targetId = -1;
                neutral.retaliateId = -1;
                neutral.stance = UnitStance::Normal;
                state.led[4] = 100;
                state.ledX[4] = nx;
                state.ledY[4] = ny;
                if (!content.sounds.effects.empty())
                    state.soundEvents.push_back(
                        content.sounds.effects.front().id);
                state.events.push_back("воин присоединился к отряду");
            }
        }
    }

    // UP_TIM: раз в 256 тиков (на тике 97, как в TIMER оригинала).
    if ((state.tick & 255) == 97) {
        for (int side = 0; side < 2; ++side)
            if (side != state.playerSide)
                updateAiUpgrades(state, content, side);
    }

    // Демо-осада замка: люди держат крепость, кунги штурмуют.
    if (state.playerSide < 0) {
        std::vector<std::pair<int, int>> fortifications;
        int castleX = -1;
        int castleY = -1;
        for (const BuildingState& b : state.buildings) {
            if (!b.alive || b.owner != 0) continue;
            const BuildingInfo* bi = content.rules.building(b.type);
            if (bi && (bi->key == "fort" || bi->key == "tower" ||
                       bi->key == "main")) {
                fortifications.emplace_back(b.cx, b.cy);
                if (castleX < 0 || bi->key == "fort") {
                    castleX = b.cx;
                    castleY = b.cy;
                }
            }
        }
        if (castleX < 0) {
            castleX = state.grid.width / 2;
            castleY = state.grid.height / 2;
        }
        if (fortifications.empty())
            fortifications.emplace_back(castleX, castleY);
        for (int dy = -10; dy <= 10; ++dy) {
            for (int dx = -10; dx <= 10; ++dx) {
                const int wx = castleX + dx;
                const int wy = castleY + dy;
                if (wx < 0 || wy < 0 || wx >= int(content.map.width) ||
                    wy >= int(content.map.height))
                    continue;
                const int tile =
                    int(content.map.tile(std::uint16_t(wx),
                                         std::uint16_t(wy)));
                const std::vector<int>& walls = content.tileRoles.wall;
                if (std::find(walls.begin(), walls.end(), tile) !=
                    walls.end()) {
                    fortifications.emplace_back(wx, wy);
                }
            }
        }

        int defenders = 0;
        int attackers = 0;
        bool removedWorkers = false;
        for (UnitState& u : state.units) {
            if (!u.alive) continue;
            if (roleOf(content, u.type) == "worker") {
                u.alive = false;
                u.hp = 0;
                u.corpseView = -1;
                u.corpseTicks = 0;
                removedWorkers = true;
                continue;
            }
            if (u.owner == 0) {
                ++defenders;
                if (u.homeX < 0 || u.homeY < 0 ||
                    !state.grid.free(u.homeX, u.homeY)) {
                    const auto& fort = fortifications[std::size_t(
                        randomBelow(state, int(fortifications.size())))];
                    for (int attempt = 0; attempt < 10; ++attempt) {
                        const int px = std::clamp(
                            fort.first + randomBelow(state, 7) - 3, 2,
                            std::max(2, state.grid.width - 3));
                        const int py = std::clamp(
                            fort.second + randomBelow(state, 7) - 3, 2,
                            std::max(2, state.grid.height - 3));
                        if (state.grid.free(px, py)) {
                            u.homeX = px;
                            u.homeY = py;
                            break;
                        }
                    }
                }
                if (u.homeX >= 0 && u.action == UnitAction::Idle &&
                    u.targetId < 0 &&
                    chebyshev(u.x / kCellUnits, u.y / kCellUnits, u.homeX,
                              u.homeY) > 16) {
                    orderMove(state, u.id, u.homeX, u.homeY);
                }
                if (isPriestUnit(content, u.type))
                    u.aiRole = AiRole::ClericGuard;
                else if (isWizardUnit(content, u.type))
                    u.aiRole = AiRole::WizardGuard;
                else
                    u.aiRole = AiRole::Guard;
            } else if (u.owner == 1) {
                ++attackers;
                if (isPriestUnit(content, u.type))
                    u.aiRole = AiRole::ClericAttack;
                else if (isWizardUnit(content, u.type))
                    u.aiRole = AiRole::WizardAttack;
                else {
                    u.aiRole = AiRole::Attacker;
                    // Не сбрасываем текущую атаку каждый тик: новый приказ
                    // только свободному бойцу или при гибели его цели.
                    if (u.action != UnitAction::Idle) {
                        if (u.targetId < 0) continue;
                        const UnitState* tgt = state.findUnit(u.targetId);
                        if (tgt && tgt->alive) continue;
                    }
                    if (u.action == UnitAction::Idle && u.targetId < 0 &&
                        u.targetBuildingId < 0) {
                        const int foe = nearestEnemyUnit(
                            state, 1, u.x / kCellUnits, u.y / kCellUnits,
                            32);
                        if (foe >= 0)
                            orderAttack(state, u.id, foe);
                        else
                            orderMove(state, u.id, castleX, castleY);
                    }
                }
            }
        }
        // Удалённые рабочие больше не должны занимать клетки в индексе.
        if (removedWorkers) state.rebuildOccupancy();

        // Плавное патрулирование защитников вокруг позиции и перехват врага:
        if ((state.tick % 40) == 2) {
            for (UnitState& u : state.units) {
                if (!u.alive || u.owner != 0) continue;
                if (u.action != UnitAction::Idle || u.targetId >= 0) continue;

                const int ux = u.x / kCellUnits;
                const int uy = u.y / kCellUnits;
                const int foe = nearestEnemyUnit(state, 0, ux, uy, 10);
                if (foe >= 0 && orderAttack(state, u.id, foe)) continue;

                const auto& fort = fortifications[std::size_t(
                    randomBelow(state, int(fortifications.size())))];
                for (int attempt = 0; attempt < 8; ++attempt) {
                    const int dx = randomBelow(state, 13) - 6;
                    const int dy = randomBelow(state, 13) - 6;
                    if (std::abs(dx) < 2 && std::abs(dy) < 2) continue;
                    const int px = std::clamp(
                        fort.first + dx, 2,
                        std::max(2, state.grid.width - 3));
                    const int py = std::clamp(
                        fort.second + dy, 2,
                        std::max(2, state.grid.height - 3));
                    if (!state.grid.free(px, py)) continue;
                    u.homeX = px;
                    u.homeY = py;
                    orderMove(state, u.id, px, py);
                    break;
                }
            }
        }

        constexpr int kMaxDemoDefenders = 10;
        constexpr int kMaxDemoAttackers = 10;
        const bool isInitialSpawn = (state.tick == 5);
        if (isInitialSpawn || (state.tick % 280) == 20) {
            // Подбор класса под роль в осаде.
            auto rollDemoUnitType = [&](int side) -> int {
                const int roll = randomBelow(state, 100);
                if (side == 0) {
                    if (roll < 42) return 3;   // лучник
                    if (roll < 72) return 4;   // мечник
                    if (roll < 86) return 8;   // всадник
                    if (roll < 94) return 5;   // священник
                    return 6;                  // волшебник
                }
                if (roll < 55) return 13;      // кунг-воин
                if (roll < 80) return 12;      // кунг-лучник
                if (roll < 92) return 17;      // кунг-всадник
                return (roll < 96) ? 14 : 15;  // некромант или варлок
            };

            auto spawnNear = [&](int side, int anchorX, int anchorY,
                                 int count, AiRole baseRole) {
                for (int k = 0; k < count; ++k) {
                    const int unitType = rollDemoUnitType(side);
                    const UnitStats* st = content.rules.unit(unitType);
                    if (!st) continue;

                    int spawnX = -1;
                    int spawnY = -1;
                    for (int r = 2; r <= 12 && spawnX < 0; ++r) {
                        for (int dy = -r; dy <= r && spawnX < 0; ++dy) {
                            for (int dx = -r; dx <= r; ++dx) {
                                if (std::abs(dx) != r &&
                                    std::abs(dy) != r)
                                    continue;
                                const int gx = anchorX + dx;
                                const int gy = anchorY + dy;
                                if (!state.grid.free(gx, gy)) continue;
                                if (nearestEnemyUnit(state, side, gx, gy,
                                                     1) >= 0)
                                    continue;
                                spawnX = gx;
                                spawnY = gy;
                                break;
                            }
                        }
                    }
                    if (spawnX < 0) continue;

                    UnitState u;
                    u.id = state.nextUnitId++;
                    u.type = unitType;
                    u.owner = side;
                    u.x = spawnX * kCellUnits + kCellUnits / 2;
                    u.y = spawnY * kCellUnits + kCellUnits / 2;
                    u.homeX = (side == 0) ? spawnX : -1;
                    u.homeY = (side == 0) ? spawnY : -1;
                    u.hp = st->health > 0 ? st->health : 60;
                    u.mana = st->mana;
                    u.defense = st->defense;
                    u.aiRole = baseRole;
                    u.action = UnitAction::Idle;
                    state.units.push_back(u);
                }
            };

            if (defenders < kMaxDemoDefenders) {
                const int batch =
                    isInitialSpawn
                        ? (kMaxDemoDefenders - defenders)
                        : std::min(4, kMaxDemoDefenders - defenders);
                spawnNear(0, castleX, castleY, batch, AiRole::Guard);
            }
            if (attackers < kMaxDemoAttackers) {
                const int angle = randomBelow(state, 4);
                const int offX = (angle == 0) ? 14 : (angle == 1 ? -14 : 0);
                const int offY = (angle == 2) ? 14 : (angle == 3 ? -14 : 0);
                const int sx = std::clamp(
                    castleX + offX, 4, std::max(4, state.grid.width - 5));
                const int sy = std::clamp(
                    castleY + offY, 4, std::max(4, state.grid.height - 5));
                const int batch =
                    isInitialSpawn
                        ? (kMaxDemoAttackers - attackers)
                        : std::min(4, kMaxDemoAttackers - attackers);
                spawnNear(1, sx, sy, batch, AiRole::Attacker);
            }
        }
    }

    if ((state.tick & 7) != 3) return;

    for (int side = 0; side < 2; ++side) {
        if (side == state.playerSide) continue;

        // Радиус тревоги HELPme: 6 на обычной сложности, 10 на высокой.
        const int alertRadius = state.aiDifficult ? 10 : 6;
        for (const BuildingState& b : state.buildings) {
            if (!b.alive || b.owner != side) continue;
            const int foe = nearestEnemyUnit(state, side, b.cx, b.cy,
                                              alertRadius);
            if (foe >= 0) {
                triggerHelpMe(state, side, b.cx, b.cy, foe, alertRadius);
                break;
            }
        }

        updateAiRoles(state, content, side);
        // Тревога: даже без собранной волны свободная охрана отвечает на
        // обнаруженного врага (иначе ИИ на картах без казарм пассивен).
        if (state.aiAlert) {
            selectGlobalTarget(state, content, side);
            for (UnitState& u : state.units) {
                if (!u.alive || u.owner != side || u.action != UnitAction::Idle ||
                    u.targetId >= 0 || u.targetBuildingId >= 0)
                    continue;
                if (!isMilitary(content, u)) continue;
                if (state.aiTargetUnitId >= 0 &&
                    orderAttack(state, u.id, state.aiTargetUnitId)) {
                    u.aiRole = AiRole::Attacker;
                } else if (state.aiTargetBuildingId >= 0 &&
                           orderAttackBuilding(state, u.id,
                                               state.aiTargetBuildingId)) {
                    u.aiRole = AiRole::Attacker;
                }
            }
        }
        updateAiWaves(state, content, side);
        if ((state.tick & 63) == 53)
            updateAiMaintenance(state, content, side);
    }
}

}  // namespace br
