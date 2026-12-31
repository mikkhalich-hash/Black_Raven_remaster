// core/sim_internal — внутренние объявления симуляции.
//
// Не публичный API: включать только из core/sim*.cpp.
// Публичные типы, приказы и stepSim остаются в core/sim.h.
//
// Зависимости: core/content.h, core/path.h, core/sim.h.
// Потокобезопасность: не потокобезопасно; один поток симуляции.
#pragma once

#include <algorithm>
#include <cstdlib>

#include "core/content.h"
#include "core/path.h"
#include "core/sim.h"

namespace br {

// Ожидание доступа к зданию: сначала база (15/30/60/100/200), затем
// удвоение с общим пределом 200 тиков = 4 c.
// Используется добычей/доставкой и движением при заторе, чтобы рабочий
// не пересчитывал A* каждый тик и не терял приказ/груз.
constexpr int kAccessRetryTicks = 15;
constexpr int kAccessRetryMax = 200;
// Бонус стоящего стрелка игрока включается после 2 с (100 тиков) без
// перемещения; на 101-м тике и далее. Действует только на игрока.
constexpr int kStandingRangeBonusTicks = 100;

// Видимая вспышка успешного заклинания или подъёма. x/y — субпиксельные
// координаты точки (как UnitState::x/y). Это не урон: только эффект.
inline void addSpellImpact(SimState& state, const Content& content, int x,
                           int y, int duration = 12) {
    const int sprite = content.effects.spriteIndex("stars");
    if (sprite < 0) return;
    ShotEffect fx;
    fx.sprite = sprite;
    fx.x0 = fx.x1 = x;
    fx.y0 = fx.y1 = y;
    fx.duration = duration;
    fx.isImpact = true;
    state.effects.push_back(fx);
}

// SOU5 «колдовство» — единый звук успешного каста (как у лечения).
inline void addSpellCastSound(SimState& state) {
    state.soundEvents.push_back(5);
}

// Отложенный прямой приказ движения: текущая атака завершена (или
// сорвалась), переходим на уже рассчитанный путь и сбрасываем её цель.
inline void applyQueuedMove(UnitState& u) {
    u.queuedMove = false;
    u.targetId = -1;
    u.targetBuildingId = -1;
    u.attackCellX = -1;
    u.attackCellY = -1;
    u.attackPhase = 0;
    u.attackTicksLeft = 0;
    u.autoTarget = false;
    u.siegeForced = false;
    u.action = UnitAction::Move;
}

// Переводит юнита в ожидание с удвоением таймера при повторной неудаче.
// Контекст приказа (harvestX/Y, harvestPhase, carryKind/Amount и т.п.)
// не трогает: вызывающий сам решает, что сохранить.
inline void enterAccessWait(UnitState& u, int base = kAccessRetryTicks) {
    u.path.clear();
    u.pathIndex = 0;
    u.targetX = -1;
    u.targetY = -1;
    u.action = UnitAction::Idle;
    u.stuckTicks = 0;
    if (base <= 0) base = kAccessRetryTicks;
    const int cap = std::max(kAccessRetryMax, base);
    const int next = (u.accessRetry > 0)
                         ? std::min(u.accessRetry * 2, cap)
                         : base;
    u.accessRetry = next;
    u.timer = next;
}

// --- общие геометрические помощники (inline, без отдельного .cpp) ---

// Центр клетки в единицах 1/256 пикселя.
inline int cellCenter(int cell) {
    return cell * kCellUnits + kCellUnits / 2;
}

// Клетка, в которой стоит юнит (по его центру).
inline int cellOf(int units) { return units / kCellUnits; }

// Направление из точки в точку (0 — юг, дальше по часовой).
inline int dirBetween(int dx, int dy) {
    const int sx = (dx > 0) ? 1 : (dx < 0 ? -1 : 0);
    const int sy = (dy > 0) ? 1 : (dy < 0 ? -1 : 0);
    for (int d = 0; d < kDirCount; ++d)
        if (dirDx(d) == sx && dirDy(d) == sy) return d;
    return 0;
}

// Стоит ли юнит достаточно близко к клетке.
//
// need — допуск в клетках: 1 для отдельной клетки (дерево), больше для
// центра здания: у дома 3x3 кайма непроходима, поэтому рабочий реально
// может встать только в 2 клетках от центра.
inline bool nearCell(const UnitState& u, int cx, int cy, int need = 1) {
    const int ux = u.x / kCellUnits;
    const int uy = u.y / kCellUnits;
    const int dx = ux > cx ? ux - cx : cx - ux;
    const int dy = uy > cy ? uy - cy : cy - uy;
    return dx <= need && dy <= need;
}

// Находится ли юнит в центре своей текущей клетки.
inline bool isCellCentered(const UnitState& u,
                           int tolerance = kSubPixel * 2) {
    const int cx = u.x / kCellUnits;
    const int cy = u.y / kCellUnits;
    return std::abs(u.x - cellCenter(cx)) <= tolerance &&
           std::abs(u.y - cellCenter(cy)) <= tolerance;
}

// Находится ли юнит ровно в центре своей клетки (без допуска).
//
// isCellCentered() с допуском 2 px удобен для «уже почти на месте», но
// выравнивание по нему останавливается, не дойдя до центра на эти 2 px.
// Поэтому доводка (охрана, бой, атака зданий) проверяет точное совпадение.
inline bool isExactlyCentered(const UnitState& u) {
    return isCellCentered(u, 0);
}

// Дошёл ли юнит до центра текущей клетки (если он ещё в движении).
// Если движение уже остановлено (Idle/Attack/etc.), возвращает true,
// чтобы юнит не завис при заблокированном пути.
inline bool alignedToCellCenter(const UnitState& u,
                                int tolerance = kSubPixel * 2) {
    if (u.action != UnitAction::Move) return true;
    return isCellCentered(u, tolerance);
}

// Ставит юнита ровно в центр текущей клетки (убирает субпиксельный сдвиг).
inline void snapToCellCenter(UnitState& u) {
    u.x = cellCenter(u.x / kCellUnits);
    u.y = cellCenter(u.y / kCellUnits);
}

// Остановка в текущей клетке: если клетка проходима, ставим юнита ровно
// в её центр (вызывать при переходе в Idle/остановке движения).
inline void settleToCellCenter(const SimState& state, UnitState& u) {
    if (state.grid.width <= 0 || state.grid.height <= 0) return;
    const int cx = u.x / kCellUnits;
    const int cy = u.y / kCellUnits;
    if (cx < 0 || cy < 0 || cx >= state.grid.width ||
        cy >= state.grid.height)
        return;
    if (!state.grid.free(cx, cy)) return;
    snapToCellCenter(u);
}

// Проверки ролей юнитов по каталогу/правилам (работают и для модов).
inline std::string unitRole(const Content& content, int type) {
    if (const UnitSprite* sp = content.catalog.byId(type))
        if (!sp->role.empty()) return sp->role;
    if (const UnitStats* st = content.rules.unit(type)) return st->role;
    return {};
}

inline bool isSiegeUnit(const Content& content, int type) {
    return unitRole(content, type) == "siege";
}

inline bool isPriestUnit(const Content& content, int type) {
    return unitRole(content, type) == "priest";
}

inline bool isWizardUnit(const Content& content, int type) {
    return unitRole(content, type) == "wizard";
}

inline bool isMageUnit(const Content& content, int type) {
    const std::string r = unitRole(content, type);
    return r == "priest" || r == "wizard";
}

inline bool usesArcherTech(const Content& content, int type) {
    const UnitStats* st = content.rules.unit(type);
    return st && (unitRole(content, type) == "archer" ||
                  st->attackType == "bow");
}

// cARC хранит отдельные строки tARChu и tARCkg. Каталог спрайтов уже знает
// фракцию типа: лист orc — кунги, остальные стрелки (включая модовые
// копии людей) используют человеческую строку.
inline int archerFactionFor(const Content& content, int type) {
    const UnitSprite* sp = content.catalog.byId(type);
    return sp && sp->sheet == "orc" ? 1 : 0;
}

// Стоящий более 2 с стрелок игрока (кроме катапульт и стеногрыза).
inline bool hasStandingShooterBonus(const SimState& state,
                                    const Content& content,
                                    const UnitState& u) {
    if (u.owner != state.playerSide) return false;
    if (u.type == 26 || isSiegeUnit(content, u.type)) return false;
    const UnitStats* st = content.rules.unit(u.type);
    return st && st->shotDamage > 0 &&
           u.standTicks > kStandingRangeBonusTicks;
}

// Дальность атаки с бонусом стоящего стрелка; для ИИ, не-стрелков и
// движущихся/недостаточно стоящих — базовая attackRangeCells.
inline int unitAttackRange(const SimState& state, const Content& content,
                           const UnitState& u) {
    int range = attackRangeCells(content, u.type);
    if (usesArcherTech(content, u.type)) {
        const int level = state.research[u.owner & 1].archer;
        const ArcherTechStep arc = archerTechFor(
            content.tech, archerFactionFor(content, u.type), level);
        if (arc.attackRange > 0) range = arc.attackRange;
    }
    if (hasStandingShooterBonus(state, content, u)) ++range;
    return range;
}

// Фактический радиус, с которого юнит игрока замечает врага: та же
// формула, что в updateCombat (scan, бонус стоянки, стойка Hold).
// Рабочие и небоевые юниты автообнаружения не имеют; для их видимости
// сохраняется fallback 2, чтобы туман не исчезал вокруг них.
inline int unitDetectionRadius(const SimState& state, const Content& content,
                               const UnitState& u) {
    const UnitStats* st = content.rules.unit(u.type);
    if (!st) return 2;
    if (unitRole(content, u.type) == "worker" ||
        (st->attack <= 0 && st->shotDamage <= 0))
        return 2;
    int reach = st->scan > 0 ? st->scan : 2;
    if (usesArcherTech(content, u.type)) {
        const int level = state.research[u.owner & 1].archer;
        const ArcherTechStep arc = archerTechFor(
            content.tech, archerFactionFor(content, u.type), level);
        if (arc.scan > 0) reach = arc.scan;
    }
    if (hasStandingShooterBonus(state, content, u)) ++reach;
    if (u.stance == UnitStance::Hold)
        reach = std::max(1, unitAttackRange(state, content, u));
    return reach;
}

// --- приказ движения, общий для move/economy/production ---
bool moveOrderInternal(SimState& state, int unitId, int x, int y,
                       bool keepHarvest, bool clearWaypoints = true,
                       const std::vector<int>* passableIds = nullptr,
                       bool keepGroupMembership = false,
                       bool playerOrder = false,
                       bool releaseBuildOrder = false);
// Запуск производства юнита для ИИ: тот же путь, что у игрока, но с
// оплатой hireCost/hireWood из пула стороны. Возвращает false, если не
// хватает ресурсов/нет требований; reason — текст причины.
bool startAiProduction(SimState& state, const Content& content,
                       BuildingState& b, int unitType,
                       std::string* reason = nullptr);

// --- шаги подсистем; stepSim вызывает их строго в этом порядке ---
void updateIdleLook(SimState& state);
void updateMovement(SimState& state, const Content& content);
// Разводит остановившихся (Idle/Attack) юнитов игрока, оказавшихся в одной
// клетке: лишние получают приказ отойти в ближайшую свободную клетку.
void resolveRestingOverlaps(SimState& state);
void updateRaise(SimState& state, const Content& content);
void updateCombat(SimState& state, const Content& content);
void updateGuardReturn(SimState& state);
void updateBuildingAttacks(SimState& state, const Content& content);
void updateManualSpells(SimState& state, const Content& content);
void updateHarvest(SimState& state, const Content& content,
                   const FogState* playerFog = nullptr);
void updatePlayerWorkerAuto(SimState& state, const Content& content,
                            const FogState* playerFog = nullptr);
void updateBuild(SimState& state, const Content& content);
void updateRepair(SimState& state, const Content& content);
// Возвращает true, если заказ остался за другим строителем (передан ему или
// уже есть назначенный). false — исполнителей не осталось.
bool handoffPrimaryBuilder(SimState& state, int departingUnitId,
                           int buildingId, int siteX, int siteY);
// Освобождает заказ уходящего строителя. Заказ передаётся другому
// исполнителю, если он есть; заложенная площадка без исполнителей остаётся
// на месте, а незаложенный приказ (ещё не оплаченный) просто снимается.
bool releaseBuildForNewOrder(SimState& state, UnitState& u);
void updateProduce(SimState& state, const Content& content);
void updateResearch(SimState& state);
void updateCorpses(SimState& state);
void updateEffects(SimState& state, const Content& content);
void spawnBuildingExplosion(SimState& state, const Content& content,
                            const BuildingState& b);
void updateSpells(SimState& state, const Content& content);
// Автоподдержка юнита игрока (autoSupport): священник лечит, некромант
// кастует «Скелеты» 19. Вызывается в начале updateCombat до автоскана.
bool tryPlayerAutoSupport(SimState& state, const Content& content,
                          UnitState& u);

// Запускает следующий приказ из UnitState::waypoints (Move/Repair/
// HarvestMine), пропуская уже недействительные. Вызывается после
// завершения текущего приказа рабочего.
bool advanceQueuedOrder(SimState& state, const Content& content, UnitState& u,
                        const FogState* fog = nullptr);

// ИИ-юнит упёрся в союзника: попросить ближайшего блокера сойти с
// terrain-маршрута на свободную боковую клетку. Возвращает true, если
// приказ уступки выдан (блокер получит makeWayTicks после прихода).
bool requestAiAllyYield(SimState& state, UnitState& requester,
                        int goalX, int goalY);

// Наносит урон юниту (общая точка для боя и магии): смерть, труп,
// ответный удар и проверка «хрустальной сферы» — в одном месте.
void damageUnit(SimState& state, UnitState& target, int force, int byId,
                bool bySpell);

// Урон по площади 3x3 (катапульта, дождь): центр получает force*3.
void damageArea(SimState& state, int owner, int cx, int cy, int force,
                int byId, bool bySpell);

// --- условия конца миссии ---
void checkTriggers(SimState& state);
void checkLevelEnd(SimState& state, const Content& content);

}  // namespace br
