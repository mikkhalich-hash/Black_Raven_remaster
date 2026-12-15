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

// Ожидание доступа к зданию: сначала 15 тиков, затем backoff до 90.
// Используется добычей/доставкой и движением при заторе, чтобы рабочий
// не пересчитывал A* каждый тик и не терял приказ/груз.
constexpr int kAccessRetryTicks = 15;
constexpr int kAccessRetryMax = 90;

// Сброс транзиентного состояния групповой атаки по юниту.
inline void clearGroupAttackOrder(UnitState& u) {
    u.groupAttackActive = false;
    u.groupAttackAtPoint = false;
    u.groupAttackMoveX = -1;
    u.groupAttackMoveY = -1;
    u.groupAttackMoveTargetId = -1;
    u.groupAttackMoveTargetX = -1;
    u.groupAttackMoveTargetY = -1;
    u.groupAttackMoveTick = -1000000;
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
    const int cap = std::max(kAccessRetryMax, base * 4);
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

// --- приказ движения, общий для move/economy/production ---
bool moveOrderInternal(SimState& state, int unitId, int x, int y,
                       bool keepHarvest, bool clearWaypoints = true,
                       const std::vector<int>* passableIds = nullptr);
// Зафиксировать formation-отряд при контакте с врагом.
void freezeSquadAtContact(SimState& state, const UnitState& contact);

// Запуск производства юнита для ИИ: тот же путь, что у игрока, но с
// оплатой hireCost/hireWood из пула стороны. Возвращает false, если не
// хватает ресурсов/нет требований; reason — текст причины.
bool startAiProduction(SimState& state, const Content& content,
                       BuildingState& b, int unitType,
                       std::string* reason = nullptr);

// --- шаги подсистем; stepSim вызывает их строго в этом порядке ---
void updateIdleLook(SimState& state);
void updateMovement(SimState& state, const Content& content);
void updateRaise(SimState& state, const Content& content);
void updateCombat(SimState& state, const Content& content);
void updateGuardReturn(SimState& state);
void updateBuildingAttacks(SimState& state, const Content& content);
void updateHarvest(SimState& state, const Content& content,
                   const FogState* playerFog = nullptr);
void updatePlayerWorkerAuto(SimState& state, const Content& content,
                            const FogState* playerFog = nullptr);
void updateBuild(SimState& state, const Content& content);
void updateRepair(SimState& state, const Content& content);
void handoffPrimaryBuilder(SimState& state, int departingUnitId,
                           int buildingId, int siteX, int siteY);
void updateProduce(SimState& state, const Content& content);
void updateResearch(SimState& state);
void updateCorpses(SimState& state);
void updateEffects(SimState& state, const Content& content);
void spawnBuildingExplosion(SimState& state, const Content& content,
                            const BuildingState& b);
void updateSpells(SimState& state, const Content& content);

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
