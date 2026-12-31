// core/sim_ai — тактический и стратегический ИИ: реализация.
#include "core/sim_ai.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "core/rules.h"
#include "core/sim_internal.h"
#include "core/tech.h"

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

int countCombatUnits(const SimState& state, const Content& content, int side) {
    int count = 0;
    for (const UnitState& u : state.units)
        if (u.alive && !u.inside && u.owner == side && isMilitary(content, u))
            ++count;
    return count;
}

// Боевые юниты, уже выделенные в волну/атаку. Стартовый гарнизон
// (Guard) в лимит не входит, иначе ИИ с большим форпостом вообще не
// начинал бы волны.
int countWaveCombatUnits(const SimState& state, const Content& content,
                         int side) {
    int count = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.inside || u.owner != side) continue;
        if (u.aiRole != AiRole::Attacker &&
            u.aiRole != AiRole::WaveRecruit)
            continue;
        if (isMilitary(content, u)) ++count;
    }
    return count;
}

int scalePercent(int value, int percent) {
    if (percent == 100 || value <= 0) return value;
    const int scaled = value * percent / 100;
    return scaled > 0 ? scaled : 1;
}

int chebyshev(int x0, int y0, int x1, int y1) {
    const int dx = std::abs(x0 - x1);
    const int dy = std::abs(y0 - y1);
    return dx > dy ? dx : dy;
}

// Стойка «Охранять» сама возвращает юнита на его клетку (guardX/guardY,
// updateGuardReturn). Если ИИ в это же время шлёт orderMove к homeX/homeY,
// два контура каждый тик отменяют друг друга: юнит делает шаг 2 px,
// охрана откатывает его и снимает приказ, ИИ выдаёт приказ заново. Внешне
// это «марш на месте» с movedThisTick == true, хотя юнит не двигается.
// Поэтому при расхождении клеток приказ ИИ уступает стойке.
bool stanceGuardOwnsReturn(const UnitState& u) {
    return u.stance == UnitStance::Guard;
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
                if (!orderMove(state, u.id, tx, ty)) {
                    const bool asked =
                        requestAiAllyYield(state, u, tx, ty);
                    u.timer = asked ? 4 : 16;
                }
            }
        }
    } else if (ai.targetBuildingId >= 0) {
        if (!orderAttackBuilding(state, u.id, ai.targetBuildingId))
            u.timer = 16;
    }
}

// Оживление трупа ИИ-магом (itTROO/ZZ19): пока труп человека или кунга
// не сгнил, маг с raise_dead ищет ближайшую цель в радиусе 20 клеток,
// не занятую другим магом, и при достаточной мане отдаёт orderRaise.
// Путь проверяем заранее до любой клетки в пределах raiseRange вокруг
// трупа (а не только до клетки самого трупа): иначе updateRaise повторял бы
// A* к занятой/недостижимой клетке. Игрок и рабочие не затрагиваются.
bool tryAiRaiseDead(SimState& state, const Content& content, UnitState& u) {
    const UnitStats* st = content.rules.unit(u.type);
    // Поднимать скелетов может только некромант (14), изучивший
    // заклинание 19. raise_dead у других типов — не отдельное право.
    if (!st || !st->canRaise || u.type != 14 ||
        state.research[u.owner & 1].cleric < 1 || u.mana < st->raiseMana)
        return false;
    if (u.owner == state.playerSide) return false;

    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    std::vector<std::pair<int, int>> candidates;  // (расстояние, id трупа)
    for (const UnitState& corpse : state.units) {
        if (corpse.alive || corpse.inside || corpse.corpseView < 0 ||
            corpse.corpseView >= 8)
            continue;
        const int d = chebyshev(ux, uy, corpse.x / kCellUnits,
                                corpse.y / kCellUnits);
        if (d >= 20) continue;  // DIST < 20, как в оригинале
        bool reserved = false;
        for (const UnitState& other : state.units) {
            if (other.alive && other.id != u.id &&
                other.raiseTargetId == corpse.id) {
                reserved = true;
                break;
            }
        }
        if (!reserved) candidates.emplace_back(d, corpse.id);
    }
    if (candidates.empty()) return false;
    std::sort(candidates.begin(), candidates.end());

    PathGrid probe = state.grid;
    if (ux < 0 || uy < 0 || ux >= probe.width || uy >= probe.height)
        return false;
    probe.blocked[std::size_t(uy) * std::size_t(probe.width) +
                  std::size_t(ux)] = 0;
    for (const auto& candidate : candidates) {
        const UnitState* corpse = state.findUnit(candidate.second);
        if (!corpse) continue;
        const int cx = corpse->x / kCellUnits;
        const int cy = corpse->y / kCellUnits;
        const int reach = std::max(1, st->raiseRange);
        for (int dy = -reach; dy <= reach; ++dy) {
            for (int dx = -reach; dx <= reach; ++dx) {
                const int nx = cx + dx;
                const int ny = cy + dy;
                if (!probe.free(nx, ny)) continue;
                if (nx == ux && ny == uy)
                    return orderRaise(state, content, u.id, corpse->id);
                if (!findPath(probe, ux, uy, nx, ny, false).empty())
                    return orderRaise(state, content, u.id, corpse->id);
            }
        }
    }
    return false;
}

// Магия ИИ в простое: лечение, баффы, призывы и боевые заклинания.
// Реакция на близкого врага (kwwMAG: 7/8 замирание, 1/8 отход) живёт в
// updateAiMageReactions и применяется только к Move/Attack, поэтому каст
// здесь не смешивается с отходом. Иначе проверка угрозы в простое
// перекрывала бы все заклинания при враге ближе 10 клеток.
bool runAiMageLogic(SimState& state, const Content& content, UnitState& u) {
    // Уже идёт к трупу: не прерывать оживление другим заклинанием/приказом.
    if (u.raiseTargetId >= 0) return true;
    // Отложенный смерч (в том числе ожидание такта TIC & 7) уже занял
    // действие мага: не выдаём повторный приказ и не сбиваем цель.
    if (u.pendingSpellId >= 0) return true;
    if (castAiMageSpell(state, content, u)) return true;
    return tryAiRaiseDead(state, content, u);
}

// kINTEL: поведение простаивающего юнита ИИ согласно его роли.
void updateAiRoles(SimState& state, const Content& content, int side) {
    AiState& ai = state.ai[side & 1];
    for (std::size_t i = 0; i < state.units.size(); ++i) {
        UnitState& u = state.units[i];
        if (!u.alive || u.owner != side || u.action != UnitAction::Idle ||
            u.targetId >= 0 || u.targetBuildingId >= 0)
            continue;
        // Уступивший проход союзник выдерживает паузу, чтобы проситель
        // успел пройти, и только потом возвращается к своей роли/посту.
        if (u.makeWayTicks > 0) continue;
        // Стойкой «Охранять» управляет updateGuardReturn. Любой приказ
        // ролей (в т.ч. orderMove через issueAttackerOrder) каждый тик
        // откатывался бы охраной — юнит «маршировал» бы на месте.
        // Бой при этом не теряется: цель подхватывает updateCombat.
        if (stanceGuardOwnsReturn(u)) continue;
        // После трусливого отхода маг удерживает позицию: новые приказы
        // движения/атаки не выдаём, но лечение/оживление доступны.
        if (u.aiHoldTicks > 0) {
            if (isMageUnit(content, u.type))
                runAiMageLogic(state, content, u);
            continue;
        }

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

// --- Ключевые рудники ИИ (AI_DIFFICULTY_PLAN, фаза 4) -------------------

struct MineUse {
    int cx = -1;
    int cy = -1;
    int workers = 0;
};

void aiBasePoint(const SimState& state, const Content& content, int side,
                 int& x, int& y) {
    const AiState& ai = state.ai[side & 1];
    if (ai.rallyX >= 0 && ai.rallyY >= 0) {
        x = ai.rallyX;
        y = ai.rallyY;
        return;
    }
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && (info->key == "main" || info->key == "main_kungi" ||
                     info->key == "fort" || info->key == "fort_kungi")) {
            x = b.cx;
            y = b.cy;
            return;
        }
    }
    x = state.grid.width / 2;
    y = state.grid.height / 2;
}

void playerArmyCenter(const SimState& state, const Content& content, int& x,
                      int& y) {
    if (state.playerSide < 0) {
        x = state.grid.width / 2;
        y = state.grid.height / 2;
        return;
    }
    long long sx = 0;
    long long sy = 0;
    int n = 0;
    for (const UnitState& u : state.units) {
        if (!u.alive || u.inside || u.owner != state.playerSide) continue;
        if (!isMilitary(content, u)) continue;
        sx += u.x / kCellUnits;
        sy += u.y / kCellUnits;
        ++n;
    }
    if (n > 0) {
        x = int(sx / n);
        y = int(sy / n);
        return;
    }
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != state.playerSide) continue;
        const BuildingInfo* info = content.rules.building(b.type);
        if (info && (info->key == "main" || info->key == "main_kungi")) {
            x = b.cx;
            y = b.cy;
            return;
        }
    }
    x = state.grid.width / 2;
    y = state.grid.height / 2;
}

std::vector<MineUse> collectAiMines(const SimState& state, const Content& content,
                                    int side) {
    std::vector<MineUse> mines;
    for (const UnitState& u : state.units) {
        // Рабочий внутри шахты всё равно считается использующим рудник.
        if (!u.alive || u.owner != side) continue;
        if (roleOf(content, u.type) != "worker" || !u.harvestMine) continue;
        if (u.harvestX < 0 || u.harvestY < 0) continue;
        bool active = false;
        for (const BuildingState& b : state.buildings) {
            if (!b.alive || b.cx != u.harvestX || b.cy != u.harvestY)
                continue;
            if (b.type == 255 && b.stock > 0) active = true;
            break;
        }
        if (!active) continue;
        auto it = std::find_if(mines.begin(), mines.end(),
                               [&](const MineUse& m) {
                                   return m.cx == u.harvestX &&
                                          m.cy == u.harvestY;
                               });
        if (it == mines.end()) {
            mines.push_back({u.harvestX, u.harvestY, 1});
        } else {
            ++it->workers;
        }
    }
    return mines;
}

int minePriority(const SimState& state, const Content& content, int side,
                 const MineUse& mine) {
    (void)content;
    int ax = 0;
    int ay = 0;
    int px = 0;
    int py = 0;
    aiBasePoint(state, content, side, ax, ay);
    playerArmyCenter(state, content, px, py);
    const int dAI = chebyshev(ax, ay, mine.cx, mine.cy);
    const int dPlayer = chebyshev(px, py, mine.cx, mine.cy);
    if (dAI > 24) return 0;
    const bool onAiSide = dAI < dPlayer;
    const bool nearArmy = dPlayer <= 12;
    const bool corridor = std::abs(dAI - dPlayer) <= 8;
    if (!onAiSide && !nearArmy && !corridor) return 0;
    int score = 100 + std::min(mine.workers, 3) * 5 + 10;
    if (onAiSide) score += 40;
    if (nearArmy) score += 30;
    if (corridor) score += 20;
    return score;
}

bool findMineGuardPost(const SimState& state, int mx, int my, int& ox,
                       int& oy) {
    for (int r = 2; r <= 5; ++r) {
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                const int x = mx + dx;
                const int y = my + dy;
                if (x < 1 || y < 1 || x >= state.grid.width - 1 ||
                    y >= state.grid.height - 1)
                    continue;
                if (!state.grid.free(x, y)) continue;
                bool busy = false;
                for (int idx = state.firstUnitAtCell(x, y); idx >= 0;
                     idx = state.nextUnitInCell(idx)) {
                    const UnitState& u = state.units[std::size_t(idx)];
                    if (u.alive && !u.inside) busy = true;
                }
                if (busy) continue;
                ox = x;
                oy = y;
                return true;
            }
        }
    }
    return false;
}

void updateAiMineGuards(SimState& state, const Content& content, int side) {
    AiState& ai = state.ai[side & 1];
    const std::vector<MineUse> used = collectAiMines(state, content, side);

    std::vector<AiMineMark> fresh;
    for (const MineUse& mine : used) {
        const int priority = minePriority(state, content, side, mine);
        if (priority <= 0) continue;
        fresh.push_back({mine.cx, mine.cy, mine.workers, state.tick,
                         priority});
    }
    std::sort(fresh.begin(), fresh.end(),
              [](const AiMineMark& a, const AiMineMark& b) {
                  return a.priority > b.priority;
              });

    int ax = 0;
    int ay = 0;
    aiBasePoint(state, content, side, ax, ay);

    auto near = [&](const UnitState& u, int x, int y, int r) {
        return u.homeX >= 0 && u.homeY >= 0 &&
               chebyshev(u.homeX, u.homeY, x, y) <= r;
    };
    auto isGuard = [&](const UnitState& u) {
        return u.alive && !u.inside && u.owner == side &&
               u.aiRole == AiRole::Guard;
    };

    // Убираем посты с рудников, которые больше не ключевые/выработаны.
    for (const AiMineMark& old : ai.mineMarks) {
        bool still = false;
        for (const AiMineMark& m : fresh)
            if (m.cx == old.cx && m.cy == old.cy) still = true;
        if (still) continue;
        for (UnitState& u : state.units) {
            if (!isGuard(u) || stanceGuardOwnsReturn(u) ||
                !near(u, old.cx, old.cy, 3))
                continue;
            bool atFresh = false;
            for (const AiMineMark& m : fresh)
                if (near(u, m.cx, m.cy, 3)) atFresh = true;
            if (atFresh) continue;
            u.homeX = ax;
            u.homeY = ay;
            if (u.action == UnitAction::Idle && u.targetId < 0)
                orderMove(state, u.id, ax, ay);
        }
    }

    // После загрузки сейва старых marks ещё нет: снимаем охрану с
    // рудников, которые больше не используются или не ключевые.
    for (UnitState& u : state.units) {
        if (!isGuard(u) || stanceGuardOwnsReturn(u) ||
            near(u, ax, ay, 3))
            continue;
        bool atMine = false;
        for (const BuildingState& b : state.buildings) {
            if (!b.alive || b.type != 255) continue;
            if (chebyshev(u.homeX, u.homeY, b.cx, b.cy) <= 3) {
                atMine = true;
                break;
            }
        }
        if (!atMine) continue;
        bool atFresh = false;
        for (const AiMineMark& m : fresh)
            if (near(u, m.cx, m.cy, 3)) atFresh = true;
        if (atFresh) continue;
        u.homeX = ax;
        u.homeY = ay;
        if (u.action == UnitAction::Idle && u.targetId < 0)
            orderMove(state, u.id, ax, ay);
    }

    int baseGuards = 0;
    for (const UnitState& u : state.units)
        if (isGuard(u) && near(u, ax, ay, 3)) ++baseGuards;

    const int maxGuards = state.aiDifficult ? 2 : 1;
    int assigned = 0;
    for (const AiMineMark& mark : fresh) {
        if (assigned >= maxGuards) break;
        bool hasGuard = false;
        for (const UnitState& u : state.units)
            if (isGuard(u) && near(u, mark.cx, mark.cy, 3)) hasGuard = true;
        if (hasGuard) {
            ++assigned;
            continue;
        }
        if (baseGuards <= 2) break;

        int postX = -1;
        int postY = -1;
        if (!findMineGuardPost(state, mark.cx, mark.cy, postX, postY))
            continue;

        for (UnitState& u : state.units) {
            if (!isGuard(u) || u.action != UnitAction::Idle ||
                u.targetId >= 0 || u.targetBuildingId >= 0 ||
                stanceGuardOwnsReturn(u) ||
                !near(u, ax, ay, 3))
                continue;
            if (!orderMove(state, u.id, postX, postY)) continue;
            u.homeX = postX;
            u.homeY = postY;
            --baseGuards;
            ++assigned;
            break;
        }
    }

    ai.mineMarks = std::move(fresh);
}

bool isPendingAiWaveProduction(const BuildingState& b,
                               const Content& content) {
    if (b.produceType < 0) return false;
    if (isSiegeUnit(content, b.produceType)) return false;
    const UnitSprite* sp = content.catalog.byId(b.produceType);
    return !sp || sp->role != "worker";
}

bool hasPendingAiWaveProduction(const SimState& state,
                                const Content& content, int side) {
    for (const BuildingState& b : state.buildings) {
        if (!b.alive || b.owner != side) continue;
        if (isPendingAiWaveProduction(b, content)) return true;
    }
    return false;
}

// Завершает собранную волну: поднимает только WaveRecruit, назначает
// задержку следующей волны и при необходимости запускает засаду levTYP=2.
// Вызывается либо сразу после заказа последнего слота (если это не
// производство), либо после появления последнего заказанного бойца.
void completeAiWave(SimState& state, const Content& content, int side) {
    AiState& ai = state.ai[side & 1];
    ai.waveAwaitingPromotion = false;

    int waveCount = 0;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        // pntATA поднимает только собранную волну (WaveRecruit).
        // Осадные, созданные производством, уже получили Attacker
        // в момент появления (P1.6) и в волну не входят; стартовые
        // катапульты-охранники не должны просыпаться все разом.
        if (u.aiRole == AiRole::WaveRecruit) {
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
            // Волна будит только магов, реально вошедших в неё
            // (WaveRecruit -> атакующая роль). Прочие удерживаемые
            // маги не дёргаются вперёд на каждой волне.
            if (isMageUnit(content, u.type)) u.aiHoldTicks = 0;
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
    // Глобальная агрессия: при 50% пауза вдвое длиннее, при 150% —
    // короче. Минимум 8 тиков, чтобы не было нулевой задержки.
    const int aggr = std::clamp(ai.aggressionPercent, 25, 200);
    if (aggr != 100) delay = std::max(8, delay * 100 / aggr);
    ai.waveTimer = (delay + randomBelow(state, 32)) * 8;
    if (waveCount > 0) {
        state.events.push_back(
            "ИИ: волна из " + std::to_string(waveCount) +
            " юнитов пошла в атаку");
    }
}

// pntACT: сбор отряда у точки сбора и отправка в атаку.
void updateAiWaves(SimState& state, const Content& content, int side) {
    AiState& ai = state.ai[side & 1];

    // Последний слот волны ушёл в обычное производство: не поднимаем
    // остальных WaveRecruit, пока заказанный боец ещё не появился.
    if (ai.waveAwaitingPromotion) {
        if (!hasPendingAiWaveProduction(state, content, side))
            completeAiWave(state, content, side);
        return;
    }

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

        // Глобальный лимит: не начинать новую волну, если ИИ уже имеет
        // заметно больше боевых юнитов, чем игрок. Старые волны при этом
        // доигрываются, чтобы ИИ не «замирал» посреди сбора.
        if (state.playerSide >= 0) {
            const int playerCombat =
                countCombatUnits(state, content, state.playerSide);
            const int aiWaveCombat =
                countWaveCombatUnits(state, content, side);
            // Считаем только выделенных в волну/атаку, а не стартовый
            // гарнизон: иначе форпост с 13 защитниками блокировал бы
            // первую волну навсегда.
            if (aiWaveCombat > playerCombat + 8) {
                ai.waveTimer = 64;
                return;
            }
        }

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
        // Глобальная агрессия: <100 — волны меньше, >100 — больше.
        waveSize = scalePercent(
            waveSize, std::clamp(ai.aggressionPercent, 25, 200));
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
        const int infantry = (side == 0) ? 4 : 13;
        bool sawCandidate = false;
        auto tryProduce = [&](int type) -> bool {
            for (BuildingState& b : state.buildings) {
                if (!b.alive || b.owner != side || b.buildProgress > 0)
                    continue;
                if (b.produceType >= 0) continue;
                const BuildingInfo* info = content.rules.building(b.type);
                if (!info) continue;
                bool canMake = false;
                for (int t : info->produces)
                    if (t == type) canMake = true;
                if (!canMake) continue;
                sawCandidate = true;
                std::string why;
                if (!startAiProduction(state, content, b, type, &why))
                    continue;
                ai.waveTimer = b.produceTicksLeft;
                ai.lastPurchaseTick = state.tick;
                ai.lastPurchaseType = type;
                return true;
            }
            return false;
        };
        if (!recruited) {
            recruited = tryProduce(desiredType);
            // Если лучник/конь недоступны по требованиям — берём пехоту.
            if (!recruited && desiredType != infantry) {
                recruited = tryProduce(infantry);
                if (recruited) ai.waveUnitType = infantry;
            }
        }
        if (!recruited) {
            if (sawCandidate) {
                // Ресурсов не хватило: не теряем слот волны, ждём и
                // пробуем снова. Иначе ИИ «съедал» бы волну без юнита.
                ai.starvedTicks += 32;
                ai.waveTimer = 32;
                return;
            }
            ai.waveTimer = 16;
        }
        --ai.waveRemaining;

        if (ai.waveRemaining <= 0) {
            if (hasPendingAiWaveProduction(state, content, side)) {
                ai.waveAwaitingPromotion = true;
            } else {
                completeAiWave(state, content, side);
            }
        }
    }
}

// REpeon + REMONT: восполнение рабочих и заказ ремонта зданий.
// С 2026-12-13 и рабочие, и ремонт оплачиваются из пула ИИ.
void updateAiMaintenance(SimState& state, const Content& content, int side) {
    int lumberjacks = 0;
    int miners = 0;
    int totalWorkers = 0;
    std::vector<UnitState*> unassigned;
    const int workerType = (side == 0) ? 0 : 9;
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side) continue;
        if (roleOf(content, u.type) != "worker") continue;
        ++totalWorkers;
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
                std::string why;
                if (!startAiProduction(state, content, b, workerType,
                                       &why)) {
                    // Аварийный клапан G4: если у ИИ не осталось ни одного
                    // рабочего и нет денег, экономика не должна умереть
                    // навсегда. Один бесплатный рабочий — только в этом
                    // случае; обычная замена платная.
                    if (totalWorkers > 0) continue;
                    b.produceType = workerType;
                    b.produceTicksLeft = 100;
                    state.events.push_back(
                        "ИИ: аварийный рабочий (экономика была пуста)");
                }
                AiState& ai = state.ai[side & 1];
                ai.lastPurchaseTick = state.tick;
                ai.lastPurchaseType = workerType;
                // REpeon: заказ рабочего отодвигает следующую волну
                // (pntDEL += 20; 20 * 8 = 160 тиков).
                ai.waveTimer += 160;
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
        if (stanceGuardOwnsReturn(u)) return;
        if (u.raiseTargetId >= 0) return;
        if (u.aiHoldTicks > 0) return;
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

// P3.4 / «трусость» ИИ-магов. Оригинальный kwwMAG при враге ближе 10
// останавливал мага (7/8) либо отправлял домой/к сбору (1/8). В ремастере
// поведение при угрозе сделано мягче для всех магов-поддержки (роли 10..17):
// 1/2 — отход, 1/2 — стоп. После отхода/останова маг удерживает позицию
// aiHoldTicks и не получает новых приказов атаки; лечение и оживление
// остаются доступны. Безопасная точка ищется по обычной сетке: маги больше
// не используют штурмовой резервный маршрут сквозь войска игрока.
constexpr int kMageDangerDistance = 10;  // враг ближе — срабатывает трусость
constexpr int kMageSafeDistance = 10;    // отходить до этой дистанции
constexpr int kMageRetreatSearch = 8;    // максимум клеток от мага до цели
constexpr int kMageHoldTicks = 160;      // ~3.2 с удержания позиции

int nearestEnemyDistance(const SimState& state, int side, int x, int y) {
    int best = 1 << 30;
    for (const UnitState& foe : state.units) {
        if (!foe.alive || foe.inside || foe.owner == side) continue;
        const int d = chebyshev(x, y, foe.x / kCellUnits, foe.y / kCellUnits);
        if (d < best) best = d;
    }
    return best;
}

bool anyEnemyUnit(const SimState& state, int side) {
    for (const UnitState& foe : state.units)
        if (foe.alive && !foe.inside && foe.owner != side) return true;
    return false;
}

bool tryMageRetreat(SimState& state, UnitState& u) {
    const int side = u.owner;
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    PathGrid probe = state.grid;
    if (ux < 0 || uy < 0 || ux >= probe.width || uy >= probe.height)
        return false;
    probe.blocked[std::size_t(uy) * std::size_t(probe.width) +
                  std::size_t(ux)] = 0;

    // 1. Ближайшая достижимая клетка на безопасной дистанции от врагов.
    for (int r = 1; r <= kMageRetreatSearch; ++r) {
        int bestX = -1;
        int bestY = -1;
        int bestLen = 1 << 30;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                const int nx = ux + dx;
                const int ny = uy + dy;
                if (!probe.free(nx, ny)) continue;
                if (nearestEnemyDistance(state, side, nx, ny) <
                    kMageSafeDistance)
                    continue;
                std::vector<int> path =
                    findPath(probe, ux, uy, nx, ny, false);
                if (path.empty()) continue;
                const int len = int(path.size());
                if (len < bestLen) {
                    bestLen = len;
                    bestX = nx;
                    bestY = ny;
                }
            }
        }
        if (bestX >= 0 && orderMove(state, u.id, bestX, bestY))
            return true;
    }

    // 2. Ближайший живой союзник, 3. точка сбора, 4. дом.
    std::vector<std::pair<int, int>> allies;
    for (const UnitState& other : state.units) {
        if (!other.alive || other.inside || other.owner != side ||
            other.id == u.id)
            continue;
        allies.emplace_back(
            chebyshev(ux, uy, other.x / kCellUnits, other.y / kCellUnits),
            other.id);
    }
    std::sort(allies.begin(), allies.end());
    for (const auto& ally : allies) {
        const UnitState* a = state.findUnit(ally.second);
        if (!a) continue;
        const int ax = a->x / kCellUnits;
        const int ay = a->y / kCellUnits;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = ax + dx;
                const int ny = ay + dy;
                if (!probe.free(nx, ny)) continue;
                if (findPath(probe, ux, uy, nx, ny, false).empty()) continue;
                if (orderMove(state, u.id, nx, ny)) return true;
            }
        }
    }
    const AiState& ai = state.ai[side & 1];
    if (ai.rallyX >= 0 && ai.rallyY >= 0 &&
        orderMove(state, u.id, ai.rallyX, ai.rallyY))
        return true;
    if (u.homeX >= 0 && u.homeY >= 0 &&
        orderMove(state, u.id, u.homeX, u.homeY))
        return true;
    return false;
}

void updateAiMageReactions(SimState& state, int side) {
    AiState& ai = state.ai[side];
    for (UnitState& u : state.units) {
        if (!u.alive || u.owner != side || u.inside) continue;
        const int role = int(u.aiRole);
        if (role < 10 || role > 17) continue;
        // Маг на страже своей клетки: отход/замирание отданы охране,
        // иначе orderMove к home/rally каждый тик откатывался бы ею.
        if (stanceGuardOwnsReturn(u)) continue;
        // Маг, идущий оживлять труп, не «замирает» по kwwMAG: иначе
        // orderStop оставлял бы raiseTargetId и оживление не завершалось.
        if (u.raiseTargetId >= 0) continue;
        const int ux = u.x / kCellUnits;
        const int uy = u.y / kCellUnits;
        // Удержание после трусливого отхода/останова. Пока на карте есть
        // живой враг, таймер обновляется: маг действительно ждёт новую
        // волну, а не дёргается к врагу каждые 160 тиков. Новую волну
        // сбрасывает updateAiWaves; без врагов удержание тоже не нужно.
        if (u.aiHoldTicks > 0) {
            if (anyEnemyUnit(state, side))
                u.aiHoldTicks = kMageHoldTicks;
            else
                u.aiHoldTicks = 0;
            continue;
        }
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

        const int threat = nearestEnemyUnit(state, side, ux, uy, 11);
        if (threat >= 0) {
            const UnitState* foe = state.findUnit(threat);
            const int dist = foe ? chebyshev(ux, uy, foe->x / kCellUnits,
                                             foe->y / kCellUnits)
                                 : 99;
            if (dist >= kMageDangerDistance) continue;
            orderStop(state, u.id);
            if (randomBelow(state, 2) == 0) tryMageRetreat(state, u);
            u.aiHoldTicks = kMageHoldTicks;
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
            u.targetBuildingId >= 0 || u.raiseTargetId >= 0 ||
            u.aiHoldTicks > 0)
            continue;
        if (u.aiRole != AiRole::Guard && u.aiRole != AiRole::Attacker &&
            u.aiRole != AiRole::WaveRecruit)
            continue;
        if (!isMilitary(content, u)) continue;
        const int aggr = std::clamp(state.ai[side & 1].aggressionPercent,
                                    25, 200);
        const int scanRadius = std::max(1, 7 * aggr / 100);
        const int b = nearestEnemyBuilding(
            state, side, u.x / kCellUnits, u.y / kCellUnits, scanRadius);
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

    // 16..18 — только священник людей (тип 5). Некромант (14) владеет
    // 19..21 и лечить/накладывать пояс не должен (07_МАГИЯ.md:60-62).
    if (u.type == 5) {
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
            if (spell == 14) {
                // Смерч идёт через тот же отложенный приказ, что и ручной:
                // он ждёт такт TIC & 7 и не даёт автоатаке перебить каст.
                if (orderSpellManual(state, content, u.id, spell, -1, fx, fy))
                    return true;
            } else if (orderSpell(state, content, u.id, spell, -1, fx, fy)) {
                return true;
            }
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
    const int moneyIdx = content.resources.moneyIndex;
    auto has = [&](const char* human, const char* kungi) {
        return hasReadyBuildingKey(state, content, side, human) ||
               hasReadyBuildingKey(state, content, side, kungi);
    };
    auto upgrade = [&](const char* branch, int& level, const char* human,
                       const char* kungi) {
        if (level >= 2) return;
        if (human && !has(human, kungi)) return;
        const TechStep next = techLevelFor(content.tech, branch, level + 1);
        if (moneyIdx >= 0 && next.cost > 0) {
            const std::pair<int, int> costs[1] = {{moneyIdx, next.cost}};
            if (state.pools[std::size_t(side & 1)].spend(side & 1, costs) !=
                SpendResult::Ok)
                return;
        }
        ++level;
    };
    upgrade("archer", rs.archer, "sawmill", "sawmill_kungi");
    upgrade("blade", rs.blade, "smith", "smith_kungi");
    upgrade("shield", rs.shield, "smith", "smith_kungi");
    upgrade("horse", rs.horse, "stable", "pen");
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
        // Стойка «Охранять» и так возвращает юнита на его клетку.
        if (stanceGuardOwnsReturn(u)) continue;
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
                // Стойка «Охранять» у демо-защитников возвращает их на
                // свои клетки; переприсвоение home и приказ к нему дали
                // бы «марш на месте» (см. stanceGuardOwnsReturn).
                const bool stanceGuard = stanceGuardOwnsReturn(u);
                if (!stanceGuard &&
                    (u.homeX < 0 || u.homeY < 0 ||
                     !state.grid.free(u.homeX, u.homeY))) {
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
                if (!stanceGuard && u.homeX >= 0 &&
                    u.action == UnitAction::Idle &&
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
                        // В демо-осаде разводим штурмующих по разным целям:
                        // иначе все выбирают одного ближайшего защитника,
                        // идут в одну клетку подхода и сливаются в кучу.
                        // Обычный ИИ этим путём не ходит (playerSide >= 0).
                        const int ux = u.x / kCellUnits;
                        const int uy = u.y / kCellUnits;
                        int foe = -1;
                        int bestDist = 1 << 30;
                        for (const UnitState& v : state.units) {
                            if (!v.alive || v.owner != 0 || v.inside) continue;
                            const int d = chebyshev(
                                ux, uy, v.x / kCellUnits, v.y / kCellUnits);
                            if (d > 32) continue;
                            bool claimed = false;
                            for (const UnitState& other : state.units) {
                                if (!other.alive || other.owner != 1 ||
                                    other.id == u.id)
                                    continue;
                                if (other.targetId == v.id) {
                                    claimed = true;
                                    break;
                                }
                            }
                            if (claimed) continue;
                            if (d < bestDist || (d == bestDist && v.id < foe)) {
                                bestDist = d;
                                foe = v.id;
                            }
                        }
                        if (foe < 0)
                            foe = nearestEnemyUnit(state, 1, ux, uy, 32);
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
                                // Вся партия спавнится в одном кадре:
                                // проверяем уже занятые юнитами клетки, иначе
                                // все бойцы встают в первую свободную клетку.
                                if (state.firstUnitAtCell(gx, gy) >= 0)
                                    continue;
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
    const int baseAlert = state.aiDifficult ? 10 : 6;
    for (int side = 0; side < 2; ++side) {
        if (side == state.playerSide) continue;
        AiState& ai = state.ai[side];
        const int alertAggr =
            std::clamp(ai.aggressionPercent, 25, 200);
        const int alertRadius =
            std::max(2, baseAlert * alertAggr / 100);

        if ((state.tick & 63) == 53) {
            updateAiMaintenance(state, content, side);
            updateAiMineGuards(state, content, side);
        }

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
                // Охрана на своей клетке не уходит в атаку по тревоге:
                // её возврат (updateGuardReturn) отменял бы приказ каждый
                // тик — см. stanceGuardOwnsReturn.
                if (stanceGuardOwnsReturn(u)) continue;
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
