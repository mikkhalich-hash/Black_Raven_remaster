// data/savegame_codec — сериализация сущностей сохранения: реализация.
#include "data/savegame_codec.h"

#include <utility>

namespace br {
namespace data {
namespace detail {

json::Value jnum(double v) {
    json::Value x;
    x.type = json::Value::Type::Number;
    x.num = v;
    return x;
}
json::Value jbool(bool v) {
    json::Value x;
    x.type = json::Value::Type::Bool;
    x.b = v;
    return x;
}
json::Value jstr(const std::string& v) {
    json::Value x;
    x.type = json::Value::Type::String;
    x.str = v;
    return x;
}
json::Value jarr() {
    json::Value x;
    x.type = json::Value::Type::Array;
    return x;
}
json::Value jobj() {
    json::Value x;
    x.type = json::Value::Type::Object;
    return x;
}

void put(json::Value& obj, const char* key, json::Value value) {
    obj.obj.push_back({key, std::move(value)});
}

int getInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}
double getNum(const json::Value& obj, const char* key, double fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asNumber(fallback) : fallback;
}
bool getBool(const json::Value& obj, const char* key, bool fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asBool(fallback) : fallback;
}
const json::Value* field(const json::Value& obj, const char* key) {
    return obj.find(key);
}

json::Value unitToJson(const UnitState& u) {
    json::Value o = jobj();
    put(o, "id", jnum(u.id));
    put(o, "type", jnum(u.type));
    put(o, "owner", jnum(u.owner));
    put(o, "x", jnum(u.x));
    put(o, "y", jnum(u.y));
    put(o, "dir", jnum(u.direction));
    put(o, "hp", jnum(u.hp));
    put(o, "def", jnum(u.defense));
    put(o, "mana", jnum(u.mana));
    put(o, "action", jnum(int(u.action)));
    put(o, "stance", jnum(int(u.stance)));
    put(o, "revert_move_only", jbool(u.revertMoveOnlyOnArrive));
    put(o, "groupMove", jbool(u.groupMove));
    put(o, "squadId", jnum(u.squadId));
    put(o, "groupOrderWait", jnum(u.groupOrderWait));
    put(o, "groupOrderWaitX", jnum(u.groupOrderWaitX));
    put(o, "groupOrderWaitY", jnum(u.groupOrderWaitY));
    put(o, "groupOrderWaiting", jbool(u.groupOrderWaiting));
    put(o, "siegeForced", jbool(u.siegeForced));
    put(o, "queuedMove", jbool(u.queuedMove));
    put(o, "timer", jnum(u.timer));
    put(o, "aiHoldTicks", jnum(u.aiHoldTicks));
    put(o, "makeWayTicks", jnum(u.makeWayTicks));
    put(o, "standTicks", jnum(u.standTicks));
    put(o, "autoSupport", jbool(u.autoSupport));
    put(o, "target", jnum(u.targetId));
    put(o, "groupTarget", jnum(u.groupTargetId));
    put(o, "groupSlotX", jnum(u.groupSlotX));
    put(o, "groupSlotY", jnum(u.groupSlotY));
    put(o, "groupBlockedTicks", jnum(u.groupBlockedTicks));
    put(o, "targetBuilding", jnum(u.targetBuildingId));
    put(o, "autoTarget", jbool(u.autoTarget));
    put(o, "autoIgnoreTarget", jnum(u.autoIgnoreTargetId));
    put(o, "autoIgnoreTicks", jnum(u.autoIgnoreTicks));
    put(o, "autoBlockedRetries", jnum(u.autoBlockedRetries));
    put(o, "guardX", jnum(u.guardX));
    put(o, "guardY", jnum(u.guardY));
    put(o, "guardReturnTries", jnum(u.guardReturnTries));
    put(o, "guardWaitTicks", jnum(u.guardWaitTicks));
    put(o, "attackCellX", jnum(u.attackCellX));
    put(o, "attackCellY", jnum(u.attackCellY));
    put(o, "phase", jnum(u.attackPhase));
    put(o, "phaseTicks", jnum(u.attackTicksLeft));
    put(o, "retaliate", jnum(u.retaliateId));
    put(o, "raise", jnum(u.raiseTargetId));
    put(o, "pendingSpell", jnum(u.pendingSpellId));
    put(o, "pendingSpellTarget", jnum(u.pendingSpellTargetId));
    put(o, "pendingSpellX", jnum(u.pendingSpellX));
    put(o, "pendingSpellY", jnum(u.pendingSpellY));
    put(o, "idleSteps", jnum(u.idleStepsLeft));
    put(o, "idlePause", jnum(u.idlePause));
    put(o, "idleStep", jnum(u.idleStep));
    put(o, "idleDelay", jnum(u.idleStepDelay));
    put(o, "corpseView", jnum(u.corpseView));
    put(o, "corpseTicks", jnum(u.corpseTicks));
    put(o, "level", jnum(u.level));
    put(o, "alive", jbool(u.alive));
    put(o, "tx", jnum(u.targetX));
    put(o, "ty", jnum(u.targetY));
    json::Value path = jarr();
    for (int c : u.path) path.arr.push_back(jnum(c));
    put(o, "path", std::move(path));
    put(o, "pathIndex", jnum(u.pathIndex));
    json::Value wps = jarr();
    for (const auto& wp : u.waypoints) {
        json::Value entry = jarr();
        entry.arr.push_back(jnum(wp.x));
        entry.arr.push_back(jnum(wp.y));
        entry.arr.push_back(jnum(int(wp.kind)));
        entry.arr.push_back(jnum(wp.buildingId));
        wps.arr.push_back(std::move(entry));
    }
    put(o, "waypoints", std::move(wps));
    put(o, "stuck", jnum(u.stuckTicks));
    put(o, "harvestPhase", jnum(u.harvestPhase));
    put(o, "harvestX", jnum(u.harvestX));
    put(o, "harvestY", jnum(u.harvestY));
    put(o, "harvestOriginX", jnum(u.harvestOriginX));
    put(o, "harvestOriginY", jnum(u.harvestOriginY));
    put(o, "mineEnterX", jnum(u.mineEnterX));
    put(o, "mineEnterY", jnum(u.mineEnterY));
    put(o, "harvestMine", jbool(u.harvestMine));
    put(o, "harvestManual", jbool(u.harvestManual));
    put(o, "hitRecentlyTicks", jnum(u.hitRecentlyTicks));
    put(o, "cargoMineX", jnum(u.cargoMineX));
    put(o, "cargoMineY", jnum(u.cargoMineY));
    put(o, "harvestTimer", jnum(u.harvestTimer));
    put(o, "carryKind", jnum(u.carryKind));
    put(o, "carryAmount", jnum(u.carryAmount));
    put(o, "baseType", jnum(u.baseType));
    put(o, "inside", jbool(u.inside));
    put(o, "buildType", jnum(u.buildType));
    put(o, "buildSiteX", jnum(u.buildSiteX));
    put(o, "buildSiteY", jnum(u.buildSiteY));
    put(o, "buildTicks", jnum(u.buildTicksLeft));
    put(o, "buildId", jnum(u.buildId));
    put(o, "buildCostPending", jbool(u.buildCostPending));
    put(o, "repairBuilding", jnum(u.repairBuildingId));
    // Отложенный на время стройки груз.
    put(o, "stashedCarryType", jnum(u.stashedCarryType));
    put(o, "stashedCarryKind", jnum(u.stashedCarryKind));
    put(o, "stashedCarryAmount", jnum(u.stashedCarryAmount));
    put(o, "stashedHarvestX", jnum(u.stashedHarvestX));
    put(o, "stashedHarvestY", jnum(u.stashedHarvestY));
    put(o, "stashedHarvestOriginX", jnum(u.stashedHarvestOriginX));
    put(o, "stashedHarvestOriginY", jnum(u.stashedHarvestOriginY));
    put(o, "stashedHarvestMine", jbool(u.stashedHarvestMine));
    put(o, "aiRole", jnum(int(u.aiRole)));
    put(o, "homeX", jnum(u.homeX));
    put(o, "homeY", jnum(u.homeY));
    put(o, "invuln", jnum(u.invulnTicks));
    put(o, "aura", jnum(u.auraTicks));
    put(o, "auraOwner", jnum(u.auraOwner));
    put(o, "summoned", jbool(u.summoned));
    return o;
}

json::Value buildingToJson(const BuildingState& b) {
    json::Value o = jobj();
    put(o, "id", jnum(b.id));
    put(o, "type", jnum(b.type));
    put(o, "owner", jnum(b.owner));
    put(o, "cx", jnum(b.cx));
    put(o, "cy", jnum(b.cy));
    put(o, "size", jnum(b.size));
    put(o, "hp", jnum(b.hp));
    put(o, "progress", jnum(b.buildProgress));
    put(o, "stock", jnum(b.stock));
    put(o, "produceType", jnum(b.produceType));
    put(o, "produceTicks", jnum(b.produceTicksLeft));
    json::Value queue = jarr();
    for (int t : b.queue) queue.arr.push_back(jnum(t));
    put(o, "queue", std::move(queue));
    put(o, "alive", jbool(b.alive));
    put(o, "canceled", jbool(b.canceled));
    put(o, "rallyX", jnum(b.rallyX));
    put(o, "rallyY", jnum(b.rallyY));
    json::Value rw = jarr();
    for (const auto& wp : b.rallyWaypoints) {
        json::Value pair = jarr();
        pair.arr.push_back(jnum(wp.first));
        pair.arr.push_back(jnum(wp.second));
        rw.arr.push_back(std::move(pair));
    }
    put(o, "rallyWaypoints", std::move(rw));
    return o;
}


}  // namespace detail
}  // namespace data
}  // namespace br
