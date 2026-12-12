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

// P1.2: разрешён ли тип юнита в волне по техпрофилю стороны.
// Повторяет pntEN: лучник — tower >= 2, конница — >= 3, катапульта — >= 4,
// священник/волшебник — по maxCleric/maxWizard, пехота — всегда.
// ВАЖНО: pntINI в оригинале всегда читает k*-блок, поэтому у ИИ профиль —
// sides[1] даже в кампании за кунгов (MASTER=1, ИИ играет за людей, side=0).
bool isWaveTypeAllowed(const Content& content, int side, int type) {
    if (!content.limits.valid) return true;
    const int limitsIndex = limitsIndexForSide(side, content.mission.human);
    if (isPriestUnit(content, type))
        return content.limits.sides[limitsIndex].maxCleric > 0;
    if (isWizardUnit(content, type))
        return content.limits.sides[limitsIndex].maxWizard > 0;
    return isUnitAllowedByFortCap(content.limits, limitsIndex, type);
}

// Ближайшее вражеское здание в радиусе (P2.3: автоатака базы).
int nearestEnemyBuilding(const SimState& state, int side, int cx, int cy,
                         int maxDist) {
    int best = -1;
    int bestD = 1 << 30;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner == side) continue;
        if (b.type == 255) continue;   // шахта не разрушается
        const int d = chebyshev(cx, cy, b.cx, b.cy);
        if (d > maxDist || d >= bestD) continue;
        bestD = d;
        best = b.id;
    }
    return best;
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
                    if (!u.alive || u.owner == side || u.inside) continue;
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
// Как в оригинале (selNEW, WSTRATEG.A80:389-403): сначала выбирается
// случайное здание игрока (кроме шахт), и только если зданий нет —
// случайный живой юнит. В бой с встречной армией юниты вступают по
// локальному скану (updateCombat).
void selectGlobalTarget(SimState& state, const Content& content, int aiSide) {
    AiState& ai = state.ai[aiSide & 1];
    if (ai.targetUnitId >= 0) {
        const UnitState* u = state.findUnit(ai.targetUnitId);
        if (!u || !u->alive || u->inside) ai.targetUnitId = -1;
    }
    if (ai.targetBuildingId >= 0) {
        const BuildingState* b = state.findBuilding(ai.targetBuildingId);
        if (!b || !b->alive) ai.targetBuildingId = -1;
    }
    if (ai.targetUnitId >= 0 || ai.targetBuildingId >= 0) return;

    std::vector<int> enemyBuildings;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner == aiSide) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && info->key == "mine") continue;
        enemyBuildings.push_back(b.id);
    }
    if (!enemyBuildings.empty()) {
        ai.targetBuildingId = enemyBuildings[std::size_t(randomBelow(
            state, int(enemyBuildings.size())))];
        return;
    }

    std::vector<int> enemyUnits;
    for (const UnitState& u : state.units)
        if (u.alive && u.owner != aiSide && !u.inside) enemyUnits.push_back(u.id);
    if (!enemyUnits.empty()) {
        ai.targetUnitId =
            enemyUnits[std::size_t(randomBelow(state, int(enemyUnits.size())))];
    }
}

// P2.2: атакующий идёт к общей цели как к точке маршрута, а в бой
// вступает по локальному скану (updateCombat). Здание — статичная цель,
// поэтому для него достаточно orderAttackBuilding (он сам подводит).
//
// P5: если приказ не построился (цель за стеной/водой или окружена),
// action остаётся Idle, и без задержки A* пересчитывался бы каждый тик.
// Поэтому неудача откладывает повтор на 16 тиков (2 такта pntACT).
void issueAttackerOrder(SimState& state, const Content& content, int aiSide,
                        UnitState& u) {
    AiState& ai = state.ai[aiSide & 1];
    selectGlobalTarget(state, content, aiSide);
    if (ai.targetUnitId >= 0) {
        const UnitState* target = state.findUnit(ai.targetUnitId);
        if (target && target->alive && !target->inside) {
            const int tx = target->x / kCellUnits;
            const int ty = target->y / kCellUnits;
            if (u.action == UnitAction::Idle &&
                (u.targetX != tx || u.targetY != ty)) {
                if (!orderMove(state, u.id, tx, ty)) u.timer = 16;
            }
        }
    } else if (ai.targetBuildingId >= 0) {
        if (!orderAttackBuilding(state, u.id, ai.targetBuildingId))
            u.timer = 16;
    }
}

// Магия ИИ в простое: лечение, баффы, призывы и боевые заклинания.
// Реакция на близкого врага (kwwMAG: 7/8 замирание, 1/8 отход) живёт в
// updateAiMageReactions и применяется только к Move/Attack, поэтому каст
// здесь не смешивается с отходом. Иначе проверка угрозы в простое
// перекрывала бы все заклинания при враге ближе 10 клеток.
bool runAiMageLogic(SimState& state, const Content& content, UnitState& u) {
    return castAiMageSpell(state, content, u);
}

// kINTEL: поведение простаивающего юнита ИИ согласно его роли.
void updateAiRoles(SimState& state, const Content& content, int side) {
    AiState& ai = state.ai[side & 1];
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        UnitState& u = state.units[i];
        if (!u.alive || u.owner != side || u.action != UnitAction::Idle ||
            u.targetId >= 0 || u.targetBuildingId >= 0)
            continue;

        const int cx = u.x / kCellUnits;
        const int cy = u.y / kCellUnits;

        switch (u.aiRole) {
            case AiRole::Guard:
                if (u.timer <= 0 && u.homeX >= 0 &&
                    chebyshev(cx, cy, u.homeX, u.homeY) > 1)
                    orderMove(state, u.id, u.homeX, u.homeY);
                break;

            case AiRole::WaveRecruit:
                if (ai.rallyX >= 0 &&
                    chebyshev(cx, cy, ai.rallyX, ai.rallyY) > 2)
                    orderMove(state, u.id, ai.rallyX, ai.rallyY);
                break;

            case AiRole::Attacker:
                // P5: после неудачного приказа (цель недостижима) не
                // пересчитывать A* каждый тик — ждём u.timer.
                if (u.timer <= 0) issueAttackerOrder(state, content, side, u);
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
                // P4.2: роль 8 — «ремонтник» по профессии; ждёт REMONT,
                // а не превращается в лесоруба на первом же тике.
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
                // То же для боевых магов без каста: повтор приказа не чаще
                // чем раз в 16 тиков, если цель недостижима.
                if (!runAiMageLogic(state, content, u) && u.timer <= 0)
                    issueAttackerOrder(state, content, side, u);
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

// P1.2: тип волны, разрешённый техпрофилем (pntEN). До 8 перебросов,
// иначе пехота — как pnxNXT в оригинале.
int rollAllowedWaveType(SimState& state, const Content& content, int side) {
    int type = rollWaveUnitType(state, side);
    for (int i = 0; i < 8 && !isWaveTypeAllowed(content, side, type); ++i)
        type = rollWaveUnitType(state, side);
    if (isWaveTypeAllowed(content, side, type)) return type;
    return (side == 0) ? 4 : 13;
}

// P1.3: однородная волна не должна состоять из магов. Если выпал маг —
// пехота или лучник (если разрешён).
int pickHomogeneousWaveType(SimState& state, const Content& content, int side) {
    const int type = rollAllowedWaveType(state, content, side);
    if (!isMageUnit(content, type)) return type;
    const int archer = (side == 0) ? 3 : 12;
    const int infantry = (side == 0) ? 4 : 13;
    if (isWaveTypeAllowed(content, side, archer) && randomBelow(state, 2) == 0)
        return archer;
    return infantry;
}

// pntACT: сбор отряда у точки сбора и отправка в атаку.
void updateAiWaves(SimState& state, const Content& content, int side) {
    AiState& ai = state.ai[side & 1];

    // Волны собираются и отправляются только при наличии хотя бы одного
    // живого достроенного здания, способного производить юнитов.
    std::vector<const BuildingState*> myBuildings;
    bool hasProducer = false;
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
        myBuildings.push_back(&b);
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && !info->produces.empty()) hasProducer = true;
    }
    if (!hasProducer) {
        ai.waveRemaining = 0;
        return;
    }

    if (ai.waveTimer > 0) return;

    if (ai.waveRemaining <= 0) {
        if (myBuildings.empty()) return;

        const BuildingState* rallyBld = myBuildings[std::size_t(
            randomBelow(state, int(myBuildings.size())))];

        // P1.4: 16 попыток найти свободную клетку вокруг случайного здания.
        int rallyX = rallyBld->cx;
        int rallyY = rallyBld->cy + rallyBld->size / 2 + 1;
        for (int attempt = 0; attempt < 16; ++attempt) {
            const int x = rallyBld->cx + randomBelow(state, 16) - 7;
            const int y = rallyBld->cy + randomBelow(state, 16) - 7;
            if (x < 1 || y < 1 || x >= state.grid.width - 1 ||
                y >= state.grid.height - 1)
                continue;
            if (!state.grid.free(x, y)) continue;
            rallyX = x;
            rallyY = y;
            break;
        }
        ai.rallyX = rallyX;
        ai.rallyY = rallyY;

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
        ai.waveRemaining = waveSize;
        // P1.3: 55/256 — однородная волна, но без магов.
        ai.waveUnitType = (randomBelow(state, 256) >= 201)
                              ? pickHomogeneousWaveType(state, content, side)
                              : -1;
        // P1.5: с шансом 1/4 перевыбрать общую цель на старте новой волны.
        if (randomBelow(state, 4) == 0) {
            ai.targetUnitId = -1;
            ai.targetBuildingId = -1;
        }
    }

    if (ai.waveRemaining > 0) {
        // Старый сейв или смена техпрофиля: однородная волна не может быть
        // магом и не может нарушать pntEN (P1.2/P1.3).
        if (ai.waveUnitType >= 0 &&
            (isMageUnit(content, ai.waveUnitType) ||
             !isWaveTypeAllowed(content, side, ai.waveUnitType)))
            ai.waveUnitType = -1;
        const int desiredType =
            (ai.waveUnitType >= 0)
                ? ai.waveUnitType
                : rollAllowedWaveType(state, content, side);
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
                ai.waveTimer = b.produceTicksLeft;
                recruited = true;
                break;
            }
        }
        if (!recruited) ai.waveTimer = 16;
        --ai.waveRemaining;

        if (ai.waveRemaining <= 0) {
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
            // levTYP == 2: случайные попытки отправить в атаку охранников ИИ,
            // находящихся неподалёку от сил противника (2 попытки на норме,
            // 5 на высокой сложности; радиус <= 20 клеток от врага).
            if (content.limits.valid && content.limits.levTyp == 2 &&
                !state.units.empty()) {
                constexpr int kAmbushMaxRange = 20;
                const int maxAttempts = state.aiDifficult ? 5 : 2;
                for (int attempt = 0; attempt < maxAttempts; ++attempt) {
                    const std::size_t idx =
                        std::size_t(randomBelow(state, int(state.units.size())));
                    UnitState& extra = state.units[idx];
                    if (!extra.alive || extra.owner != side) continue;
                    if (roleOf(content, extra.type) == "worker" ||
                        roleOf(content, extra.type) == "hero")
                        continue;
                    if (extra.aiRole != AiRole::Guard) continue;

                    const int ex = extra.x / kCellUnits;
                    const int ey = extra.y / kCellUnits;
                    bool inRange = false;
                    for (const UnitState& foe : state.units) {
                        if (!foe.alive || foe.owner == side || foe.inside)
                            continue;
                        if (chebyshev(ex, ey, foe.x / kCellUnits,
                                      foe.y / kCellUnits) <=
                            kAmbushMaxRange) {
                            inRange = true;
                            break;
                        }
                    }
                    if (!inRange) {
                        for (const BuildingState& fb : state.buildings) {
                            if (!fb.alive || fb.owner == side) continue;
                            if (chebyshev(ex, ey, fb.cx, fb.cy) <=
                                kAmbushMaxRange) {
                                inRange = true;
                                break;
                            }
                        }
                    }
                    if (!inRange) continue;

                    extra.aiRole = AiRole::Attacker;
                    ++waveCount;
                }
            }

            const int baseDelay =
                (content.limits.valid && content.limits.levDel > 0)
                    ? content.limits.levDel
                    : 150;
            // UP_DIF (Глава 08 §7): на высокой сложности пауза (x>>1)+(x>>2).
            int delay = baseDelay;
            if (state.aiDifficult) delay = (delay >> 1) + (delay >> 2);
            ai.waveTimer = (delay + randomBelow(state, 32)) * 8;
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
    int lumberjacks = 0;
    int miners = 0;
    std::vector<UnitState*> unassigned;
    const int workerType = (side == 0) ? 0 : 9;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (roleOf(content, u.type) != "worker") continue;
        if (u.aiRole == AiRole::Lumberjack)
            ++lumberjacks;
        else if (u.aiRole == AiRole::Miner)
            ++miners;
        else if (u.aiRole != AiRole::Builder)
            unassigned.push_back(&u);
    }

    // P4.2: цели по профессиям (peon_W[0] — лес, peon_W[1] — золото).
    const int targetWood =
        (content.limits.valid && content.limits.peonWood > 0)
            ? content.limits.peonWood
            : 2;
    const int targetGold =
        (content.limits.valid && content.limits.peonGold > 0)
            ? content.limits.peonGold
            : 1;

    for (UnitState* u : unassigned) {
        if (lumberjacks < targetWood) {
            u->aiRole = AiRole::Lumberjack;
            ++lumberjacks;
        } else if (miners < targetGold) {
            u->aiRole = AiRole::Miner;
            ++miners;
        } else {
            u->aiRole = AiRole::Lumberjack;
            ++lumberjacks;
        }
    }
    // Если перекос уже сложился — мягко переводим только простаивающих.
    for (UnitState& u : state.units) {
        if (u.owner != side || !u.alive || u.action != UnitAction::Idle ||
            u.harvestX >= 0)
            continue;
        if (lumberjacks <= targetWood || miners >= targetGold) break;
        if (u.aiRole != AiRole::Lumberjack) continue;
        u.aiRole = AiRole::Miner;
        --lumberjacks;
        ++miners;
    }
    for (UnitState& u : state.units) {
        if (u.owner != side || !u.alive || u.action != UnitAction::Idle ||
            u.harvestX >= 0)
            continue;
        if (miners <= targetGold || lumberjacks >= targetWood) break;
        if (u.aiRole != AiRole::Miner) continue;
        u.aiRole = AiRole::Lumberjack;
        --miners;
        ++lumberjacks;
    }

    const int targetWorkers = std::max(1, targetWood + targetGold);
    if (lumberjacks + miners < targetWorkers) {
        for (BuildingState& b : state.buildings) {
            if (!b.alive || b.owner != side || b.buildProgress > 0) continue;
            if (b.produceType >= 0) continue;
            const BuildingInfo* info = content.rules.building(b.type);
            if (info && (info->key == "main" ||
                         info->key == "main_kungi")) {
                b.produceType = workerType;
                b.produceTicksLeft = 100;
                // REpeon: заказ рабочего отодвигает следующую волну
                // (pntDEL += 20; 20 * 8 = 160 тиков).
                state.ai[side & 1].waveTimer += 160;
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

// P3.2: поводок охраны. В окне (tick & 63) < 48 каждый тик проверяется
// один AI-юнит; если это охранник дальше 6 клеток от дома — с шансом 1/16
// он отправляется домой.
void updateAiGuardLeash(SimState& state, int side) {
    const int slot = state.tick & 63;
    if (slot >= 48) return;
    int index = 0;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.inside) continue;
        if (index++ != slot) continue;
        if (u.aiRole != AiRole::Guard || u.homeX < 0 || u.homeY < 0) return;
        if (u.action == UnitAction::Move && u.targetX == u.homeX &&
            u.targetY == u.homeY)
            return;
        if (chebyshev(u.x / kCellUnits, u.y / kCellUnits, u.homeX,
                      u.homeY) <= 6)
            return;
        if (randomBelow(state, 16) != 0) return;
        orderMove(state, u.id, u.homeX, u.homeY);
        return;
    }
}

// P3.4: контур kwwMAG для магов в движении/атаке (action 3/28 оригинала).
// В простое те же правила выполняет runAiMageLogic (вместе с заклинаниями).
void updateAiMageReactions(SimState& state, int side) {
    AiState& ai = state.ai[side];
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.inside) continue;
        const int role = int(u.aiRole);
        if (role < 10 || role > 17) continue;
        if (u.action != UnitAction::Move && u.action != UnitAction::Attack)
            continue;

        // Точка отхода: домашняя клетка охраны, иначе точка сбора.
        const int rx = (u.homeX >= 0) ? u.homeX : ai.rallyX;
        const int ry = (u.homeY >= 0) ? u.homeY : ai.rallyY;

        // Уже идёт в точку отхода — не сбрасывать приказ. Иначе на каждом
        // следующем тике маг снова попадает в этот контур и с шансом 7/8
        // останавливает сам себя (orderStop), так и не дойдя до дома/сбора.
        if (u.action == UnitAction::Move && rx >= 0 && ry >= 0 &&
            u.targetX == rx && u.targetY == ry)
            continue;

        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        const int threat = nearestEnemyUnit(state, side, ux, uy, 11);
        if (threat >= 0) {
            const UnitState* foe = state.findUnit(threat);
            const int dist = foe ? chebyshev(ux, uy, foe->x / kCellUnits,
                                             foe->y / kCellUnits)
                                 : 99;
            if (dist >= 10) continue;
            if (randomBelow(state, state.aiDifficult ? 2 : 8) != 0) {
                orderStop(state, u.id);
                continue;
            }
            if (rx >= 0 && ry >= 0)
                orderMove(state, u.id, rx, ry);
            else
                orderStop(state, u.id);
        } else if (randomBelow(state, 16) == 0) {
            orderStop(state, u.id);
        }
    }
}

// P2.3: простаивающий боец ИИ сам начинает бить здание игрока в радиусе 7.
void updateAiBuildingScan(SimState& state, const Content& content, int side) {
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.inside) continue;
        if (u.action != UnitAction::Idle || u.targetId >= 0 ||
            u.targetBuildingId >= 0)
            continue;
        if (u.aiRole != AiRole::Guard && u.aiRole != AiRole::Attacker &&
            u.aiRole != AiRole::WaveRecruit)
            continue;
        if (!isMilitary(content, u)) continue;
        const int b = nearestEnemyBuilding(
            state, side, u.x / kCellUnits, u.y / kCellUnits, 7);
        if (b >= 0) orderAttackBuilding(state, u.id, b);
    }
}

}  // namespace

// Магическая часть ИИ-мага (WWIZARD.A80:10..17): лечение, пояс, призывы.
//
// Логика ролей (пороги маны 60/120/239 = уровни веток 1..3):
//   10 ClericGuard   — лечение 16 с шансом 1/16;
//   12..14 священник — лечение 16 каждый тик, роль 14+ и maxCleric>=3 —
//                      «Огненный пояс» 18 на союзного атакующего без ауры;
//   11 WizardGuard   — призыв ур.1/3, огненный дождь при maxWizard>=2;
//   15..17 волшебник — призыв ур.1, дождь при maxWizard>=2 (роль 16+),
//                      призыв ур.3 при maxWizard>=3 (роль 17+).
//
// ИИ всегда читает техпрофиль из k*-блока (pntINI), см. limitsIndexForSide.
// Вызывается из runAiMageLogic для Idle-ролей; kwwMAG-реакция на угрозу
// выполняется отдельно в updateAiMageReactions (Move/Attack).
bool castAiMageSpell(SimState& state, const Content& content, UnitState& u) {
    const int side = u.owner & 1;
    const bool limitsOk = content.limits.valid;
    const SideLimits& lim =
        content.limits.sides[limitsIndexForSide(side, state.playerSide)];
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;

    if (isPriestUnit(content, u.type)) {
        // 18 «Огненный пояс»: роль 14+ (атакующий ур. 3), ветка открыта.
        if ((!limitsOk || lim.maxCleric >= 3) && int(u.aiRole) >= 14 &&
            u.mana >= 239) {
            for (const UnitState& ally : state.units) {
                if (!ally.alive || ally.owner != u.owner || ally.id == u.id ||
                    ally.auraTicks > 0)
                    continue;
                // Только атакующие роли: 3 — боец, 12..17 — маги атаки.
                const int r = int(ally.aiRole);
                if (r != int(AiRole::Attacker) && (r < 12 || r > 17))
                    continue;
                if (chebyshev(ux, uy, ally.x / kCellUnits,
                              ally.y / kCellUnits) <= 8 &&
                    orderSpell(state, content, u.id, 18, ally.id, 0, 0))
                    return true;
            }
        }
        // 16 «Лечение»: охранник — 1/16 за тик, атакующие — каждый тик.
        // Работает для священника (5) и некроманта (14): casterAllows
        // разрешает 16..21 обоим (роль priest).
        if (u.mana >= 60) {
            const bool guard = u.aiRole == AiRole::ClericGuard;
            if (!guard || randomBelow(state, 16) == 0) {
                for (const UnitState& ally : state.units) {
                    if (!ally.alive || ally.owner != u.owner) continue;
                    const UnitStats* st = content.rules.unit(ally.type);
                    if (!st || ally.hp >= st->health - 15) continue;
                    if (chebyshev(ux, uy, ally.x / kCellUnits,
                                  ally.y / kCellUnits) > 8)
                        continue;
                    if (orderSpell(state, content, u.id, 16, ally.id, 0, 0))
                        return true;
                }
            }
        }
        return false;
    }

    if (isWizardUnit(content, u.type)) {
        const bool guard = u.aiRole == AiRole::WizardGuard;
        const int foeId = nearestEnemyUnit(state, u.owner, ux, uy, 8);
        int fx = ux;
        int fy = uy;
        if (foeId >= 0) {
            if (const UnitState* f = state.findUnit(foeId)) {
                fx = f->x / kCellUnits;
                fy = f->y / kCellUnits;
            }
        }

        // Призыв ур. 3: 12 (люди) / 15 (кунги).
        if ((!limitsOk || lim.maxWizard >= 3) &&
            (guard || int(u.aiRole) >= 17) && u.mana >= 239) {
            const int spell = (u.type == 6) ? 12 : 15;
            if (orderSpell(state, content, u.id, spell, -1, ux, uy))
                return true;
        }
        // Огненный дождь / смерч: 11 (люди) / 14 (кунги).
        if ((!limitsOk || lim.maxWizard >= 2) &&
            (guard || int(u.aiRole) >= 16) && foeId >= 0 && u.mana >= 120) {
            const int spell = (u.type == 6) ? 11 : 14;
            if (orderSpell(state, content, u.id, spell, -1, fx, fy))
                return true;
        }
        // Призыв ур. 1: 10 (люди) / 13 (кунги).
        if (u.mana >= 60 && (foeId >= 0 || u.mana >= 239)) {
            const int spell = (u.type == 6) ? 10 : 13;
            if (orderSpell(state, content, u.id, spell, -1, ux, uy))
                return true;
        }
    }
    return false;
}

void triggerHelpMe(SimState& state, int side, int cx, int cy, int byId,
                   int radius, int levTyp) {
    if (!state.aiEnabled || side == state.playerSide) return;
    // P3.1: юнит, только что занявший пост по ZAMENA, не должен в этом же
    // проходе снова попасть под HELPme (иначе при levTYP >= 1 его тут же
    // перевели бы в Attacker и пост остался бы пустым).
    std::vector<int> substituted;
    for (UnitState& u : state.units) {
        if (!substituted.empty() &&
            std::find(substituted.begin(), substituted.end(), u.id) !=
                substituted.end())
            continue;
        if (!u.alive || u.owner != side || u.id == byId) continue;
        const int dist = chebyshev(u.x / kCellUnits, u.y / kCellUnits, cx, cy);
        if (dist > radius) continue;
        // P3.1: не перебивать Move/Harvest/Build/Repair.
        if (u.action != UnitAction::Idle &&
            u.action != UnitAction::Attack)
            continue;

        const bool combatRole = u.aiRole == AiRole::Guard ||
                                u.aiRole == AiRole::Attacker ||
                                u.aiRole == AiRole::WaveRecruit;
        if (!combatRole) {
            // Рабочие и маги: только остановиться, в бой не втягивать.
            orderStop(state, u.id);
            continue;
        }
        if (u.targetId >= 0 || u.targetBuildingId >= 0) continue;
        if (!orderAttack(state, u.id, byId)) continue;

        // P3.1: ZAMENA. Пост охранника всегда занимает WaveRecruit того же
        // типа (как в оригинале), а levTYP >= 1 определяет только переход
        // самого охранника в Attacker. При levTYP == 0 он остаётся Guard и
        // после боя вернётся домой, но пост уже подменён.
        if (u.aiRole == AiRole::Guard && u.homeX >= 0) {
            for (UnitState& sub : state.units) {
                if (sub.alive && sub.owner == side &&
                    sub.type == u.type &&
                    sub.aiRole == AiRole::WaveRecruit) {
                    sub.aiRole = AiRole::Guard;
                    sub.homeX = u.homeX;
                    sub.homeY = u.homeY;
                    substituted.push_back(sub.id);
                    break;
                }
            }
        }
        if (u.aiRole == AiRole::Guard && levTyp >= 1) {
            u.aiRole = AiRole::Attacker;
            u.homeX = -1;
            u.homeY = -1;
        }
    }
}

void updateAiUpgrades(SimState& state, const Content& content, int side) {
    // TIMER / UP_TIM (Глава 08 §3): раз в 256 тиков при LEVEL + TIC_UP >= 53
    // технологии ИИ растут до уровня 2.
    AiState& ai = state.ai[side & 1];
    ++ai.upgradeCounter;
    const int levelNum = content.limits.valid ? content.limits.level : 1;
    if (levelNum + ai.upgradeCounter < 53) return;
    ai.upgradeCounter = 0;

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

    AiState& ai = state.ai[side & 1];
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        // OUTme: призванные/нейтральные существа (типы 18+) не поддаются
        // панике при смерти союзников.
        if (u.type >= 18) continue;
        if (chebyshev(u.x / kCellUnits, u.y / kCellUnits, cx, cy) >= 9)
            continue;
        if (u.aiRole == AiRole::Guard && u.homeX >= 0) {
            orderMove(state, u.id, u.homeX, u.homeY);
        } else if (u.aiRole == AiRole::Attacker ||
                   (int(u.aiRole) >= 12 && int(u.aiRole) <= 17)) {
            // P3.3: отступивший возвращается в следующую волну, а не в бой.
            u.aiRole = AiRole::WaveRecruit;
            u.targetId = -1;
            u.targetBuildingId = -1;
            if (ai.rallyX >= 0 && ai.rallyY >= 0)
                orderMove(state, u.id, ai.rallyX, ai.rallyY);
        }
    }
}

void updateAI(SimState& state, const Content& content) {
    if (!state.aiEnabled || state.outcome != MissionOutcome::None) return;
    // P5: таймеры волн у каждой AI-стороны свои, тикают каждый тик.
    for (int s = 0; s < 2; ++s)
        if (s != state.playerSide && state.ai[s].waveTimer > 0)
            --state.ai[s].waveTimer;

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

    // P2.1: разные контуры ИИ тикают с разной частотой.
    //  * роли и selTAR — каждый тик (kINTEL);
    //  * автоатака зданий — каждый второй тик;
    //  * тревога и волны — раз в 8 тиков (pntACT, фаза 5);
    //  * обслуживание — раз в 64 (тик 53);
    //  * апгрейды — раз в 256 (тик 97, уже выше).
    const int alertRadius = state.aiDifficult ? 10 : 6;
    for (int side = 0; side < 2; ++side) {
        if (side == state.playerSide) continue;
        AiState& ai = state.ai[side];

        if ((state.tick & 63) == 53)
            updateAiMaintenance(state, content, side);

        updateAiGuardLeash(state, side);

        // selTAR каждый тик: цель проверяется/выбирается, даже если
        // атакующих сейчас нет.
        selectGlobalTarget(state, content, side);
        updateAiRoles(state, content, side);

        // Реакция магов на угрозу — после ролей: если роль отдала приказ
        // движения/атаки, kwwMAG-контур может его затормозить (7/8), а
        // мага, который в простое кастует заклинание, не трогает. Раньше
        // контур шёл до ролей, и роли каждый тик заново отменяли стоп.
        updateAiMageReactions(state, side);

        if ((state.tick & 1) == 1)
            updateAiBuildingScan(state, content, side);

        if ((state.tick & 7) == 5) {
            for (const BuildingState& b : state.buildings) {
                if (!b.alive || b.owner != side) continue;
                const int foe = nearestEnemyUnit(state, side, b.cx, b.cy,
                                                  alertRadius);
                if (foe >= 0) {
                    triggerHelpMe(state, side, b.cx, b.cy, foe, alertRadius,
                                  state.aiLevTyp);
                    break;
                }
            }
            updateAiWaves(state, content, side);
        }

        // Тревога: даже без собранной волны свободная охрана отвечает на
        // обнаруженного врага (иначе ИИ на картах без казарм пассивен).
        if (ai.alert) {
            for (UnitState& u : state.units) {
                if (!u.alive || u.owner != side ||
                    u.action != UnitAction::Idle || u.targetId >= 0 ||
                    u.targetBuildingId >= 0)
                    continue;
                if (!isMilitary(content, u) || isMageUnit(content, u.type))
                    continue;
                u.aiRole = AiRole::Attacker;
                // Тот же кулдаун после неудачного приказа, иначе тревога
                // заново запускала бы A* каждый тик.
                if (u.timer <= 0) issueAttackerOrder(state, content, side, u);
            }
        }
    }
}

}  // namespace br
