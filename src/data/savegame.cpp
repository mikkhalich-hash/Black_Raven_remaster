// data/savegame — сохранение и загрузка: реализация.
#include "data/savegame.h"

#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/file_io.h"
#include "core/json.h"
#include "core/map.h"
#include "core/path.h"
#include "core/resources.h"
#include "core/tile_rects.h"
#include "core/tileset.h"

namespace br {
namespace data {

namespace {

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

int getInt(const json::Value& obj, const char* key, int fallback = 0) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}
double getNum(const json::Value& obj, const char* key, double fallback = 0.0) {
    const json::Value* v = obj.find(key);
    return v ? v->asNumber(fallback) : fallback;
}
bool getBool(const json::Value& obj, const char* key, bool fallback = false) {
    const json::Value* v = obj.find(key);
    return v ? v->asBool(fallback) : fallback;
}
const json::Value* field(const json::Value& obj, const char* key) {
    return obj.find(key);
}

json::Value unitJson(const UnitState& u) {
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
    put(o, "timer", jnum(u.timer));
    put(o, "target", jnum(u.targetId));
    put(o, "targetBuilding", jnum(u.targetBuildingId));
    put(o, "attackCellX", jnum(u.attackCellX));
    put(o, "attackCellY", jnum(u.attackCellY));
    put(o, "phase", jnum(u.attackPhase));
    put(o, "phaseTicks", jnum(u.attackTicksLeft));
    put(o, "retaliate", jnum(u.retaliateId));
    put(o, "raise", jnum(u.raiseTargetId));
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
    put(o, "stuck", jnum(u.stuckTicks));
    put(o, "harvestPhase", jnum(u.harvestPhase));
    put(o, "harvestX", jnum(u.harvestX));
    put(o, "harvestY", jnum(u.harvestY));
    put(o, "harvestOriginX", jnum(u.harvestOriginX));
    put(o, "harvestOriginY", jnum(u.harvestOriginY));
    put(o, "mineEnterX", jnum(u.mineEnterX));
    put(o, "mineEnterY", jnum(u.mineEnterY));
    put(o, "harvestMine", jbool(u.harvestMine));
    put(o, "harvestTimer", jnum(u.harvestTimer));
    put(o, "carryKind", jnum(u.carryKind));
    put(o, "carryAmount", jnum(u.carryAmount));
    put(o, "baseType", jnum(u.baseType));
    put(o, "inside", jbool(u.inside));
    put(o, "buildType", jnum(u.buildType));
    put(o, "buildTicks", jnum(u.buildTicksLeft));
    put(o, "buildId", jnum(u.buildId));
    put(o, "repairBuilding", jnum(u.repairBuildingId));
    put(o, "stashedCarryType", jnum(u.stashedCarryType));
    put(o, "stashedCarryKind", jnum(u.stashedCarryKind));
    put(o, "stashedCarryAmount", jnum(u.stashedCarryAmount));
    put(o, "stashedHarvestX", jnum(u.stashedHarvestX));
    put(o, "stashedHarvestY", jnum(u.stashedHarvestY));
    put(o, "stashedHarvestOriginX", jnum(u.stashedHarvestOriginX));
    put(o, "stashedHarvestOriginY", jnum(u.stashedHarvestOriginY));
    put(o, "stashedHarvestMine", jbool(u.stashedHarvestMine));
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

json::Value buildingJson(const BuildingState& b) {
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
    return o;
}

}  // namespace

std::uint32_t crc32(const std::string& data) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char c : data) {
        crc ^= c;
        for (int k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

std::string saveGame(const SimState& state, const Content& content,
                     const std::string& path, const FogState* fog,
                     const std::vector<int>* groups) {
    json::Value payload = jobj();
    put(payload, "format", jstr("blackraven.save/1"));
    put(payload, "tick", jnum(state.tick));
    put(payload, "rng", jnum(state.rng));
    put(payload, "nextUnit", jnum(state.nextUnitId));
    put(payload, "nextBuilding", jnum(state.nextBuildingId));
    put(payload, "outcome", jnum(int(state.outcome)));
    put(payload, "playerSide", jnum(state.playerSide));
    put(payload, "aiEnabled", jnum(state.aiEnabled));
    put(payload, "aiDifficult", jnum(state.aiDifficult));
    put(payload, "aiUpgradeCounter", jnum(state.aiUpgradeCounter));
    put(payload, "aiWaveTimer", jnum(state.aiWaveTimer));
    put(payload, "aiWaveSize", jnum(state.aiWaveSize));
    put(payload, "aiAlert", jnum(state.aiAlert));
    put(payload, "waveActivated", jbool(state.waveActivated));
    put(payload, "waveActivationOffset", jnum(state.waveActivationOffset));
    put(payload, "timedAssault", jbool(state.timedAssault));
    put(payload, "bossPatched", jbool(state.bossPatched));
    put(payload, "caveHeroSeen", jbool(state.caveHeroSeen));
    put(payload, "aiRallyX", jnum(state.aiRallyX));
    put(payload, "aiRallyY", jnum(state.aiRallyY));
    put(payload, "aiWaveRemaining", jnum(state.aiWaveRemaining));
    put(payload, "aiWaveUnitType", jnum(state.aiWaveUnitType));
    put(payload, "aiTargetUnit", jnum(state.aiTargetUnitId));
    put(payload, "aiTargetBuilding", jnum(state.aiTargetBuildingId));
    put(payload, "enemiesAtStart", jnum(state.enemiesAtStart));
    put(payload, "endCondition", jnum(int(state.endCondition)));
    put(payload, "revealX", jnum(state.revealX));
    put(payload, "revealY", jnum(state.revealY));
    put(payload, "revealRadius", jnum(state.revealRadius));
    put(payload, "revealTicks", jnum(state.revealTicks));

    // Метаданные уровня для подземелий, условий победы и музыки.
    {
        json::Value lvl = jobj();
        put(lvl, "valid", jbool(content.levelFile.valid));
        put(lvl, "fromJson", jbool(content.levelFile.fromJson));
        put(lvl, "name", jstr(content.levelFile.name));
        put(lvl, "campaign", jstr(content.levelFile.campaign));
        put(lvl, "number", jnum(content.levelFile.number));
        put(lvl, "master", jnum(content.levelFile.master));
        put(lvl, "mapType", jnum(content.levelFile.mapType));
        put(lvl, "biome", jnum(content.levelFile.biome));
        put(lvl, "music", jnum(content.levelFile.music));
        put(lvl, "endCondition", jstr(content.levelFile.endCondition));
        put(payload, "level", std::move(lvl));
    }

    json::Value map = jobj();
    put(map, "width", jnum(content.map.width));
    put(map, "height", jnum(content.map.height));
    json::Value tiles = jarr();
    for (std::uint8_t t : content.map.tiles) tiles.arr.push_back(jnum(t));
    put(map, "tiles", std::move(tiles));
    json::Value mines = jarr();
    for (const MineStock& m : content.map.mineStocks) {
        json::Value mo = jobj();
        put(mo, "x", jnum(m.x));
        put(mo, "y", jnum(m.y));
        put(mo, "trips", jnum(m.trips));
        mines.arr.push_back(std::move(mo));
    }
    put(map, "mines", std::move(mines));
    put(payload, "map", std::move(map));

    json::Value units = jarr();
    for (const UnitState& u : state.units) units.arr.push_back(unitJson(u));
    put(payload, "units", std::move(units));

    json::Value buildings = jarr();
    for (const BuildingState& b : state.buildings)
        buildings.arr.push_back(buildingJson(b));
    put(payload, "buildings", std::move(buildings));

    json::Value razed = jarr();
    for (const BuildingState& b : state.razedBuildings)
        razed.arr.push_back(buildingJson(b));
    put(payload, "razed", std::move(razed));

    json::Value pools = jarr();
    for (const ResourcePool& pool : state.pools) {
        json::Value side = jarr();
        for (int k = 0; k < pool.kindCount(); ++k)
            side.arr.push_back(jnum(pool.amount(0, k)));
        pools.arr.push_back(std::move(side));
    }
    // Второй проход по сторонам: amount(side, kind) требует номер стороны.
    for (std::size_t side = 0; side < state.pools.size(); ++side) {
        for (int k = 0; k < state.pools[side].kindCount(); ++k)
            pools.arr[side].arr[std::size_t(k)] =
                jnum(state.pools[side].amount(int(side), k));
    }
    put(payload, "pools", std::move(pools));

    json::Value research = jarr();
    for (int side = 0; side < 2; ++side) {
        json::Value s = jarr();
        const SideResearch& r = state.research[side];
        for (int v : {r.archer, r.blade, r.shield, r.horse, r.cleric, r.wizard,
                      r.development})
            s.arr.push_back(jnum(v));
        research.arr.push_back(std::move(s));
    }
    put(payload, "research", std::move(research));

    json::Value ticks = jarr();
    for (int v : state.researchTicks) ticks.arr.push_back(jnum(v));
    put(payload, "researchTicks", std::move(ticks));

    json::Value triggers = jarr();
    for (const Trigger& t : state.triggers) triggers.arr.push_back(jbool(t.fired));
    put(payload, "triggers", std::move(triggers));

    json::Value fields = jarr();
    for (const SpellField& f : state.spellFields) {
        json::Value o = jobj();
        put(o, "x", jnum(f.x));
        put(o, "y", jnum(f.y));
        put(o, "radius", jnum(f.radius));
        put(o, "damage", jnum(f.damage));
        put(o, "rnd", jnum(f.damageRandom));
        put(o, "period", jnum(f.period));
        put(o, "ticks", jnum(f.ticks));
        put(o, "owner", jnum(f.owner));
        put(o, "spell", jnum(f.spell));
        put(o, "drops", jnum(f.drops));
        put(o, "vx", jnum(f.vx));
        put(o, "vy", jnum(f.vy));
        fields.arr.push_back(std::move(o));
    }
    put(payload, "spellFields", std::move(fields));

    json::Value wallHits = jarr();
    for (const auto& kv : state.wallHits) {
        json::Value item = jobj();
        put(item, "cell", jnum(kv.first));
        put(item, "hits", jnum(kv.second));
        wallHits.arr.push_back(std::move(item));
    }
    put(payload, "wallHits", std::move(wallHits));

    // Летящие снаряды и взрывы (отложенный урон).
    json::Value effects = jarr();
    for (const ShotEffect& e : state.effects) {
        json::Value o = jobj();
        put(o, "sprite", jnum(e.sprite));
        put(o, "frame", jnum(e.frame));
        put(o, "x0", jnum(e.x0));
        put(o, "y0", jnum(e.y0));
        put(o, "x1", jnum(e.x1));
        put(o, "y1", jnum(e.y1));
        put(o, "ticks", jnum(e.ticks));
        put(o, "duration", jnum(e.duration));
        put(o, "impactSprite", jnum(e.impactSprite));
        put(o, "isImpact", jbool(e.isImpact));
        put(o, "direction", jnum(e.direction));
        put(o, "directional", jbool(e.directional));
        put(o, "impactUnit", jbool(e.impactUnit));
        put(o, "targetUnitId", jnum(e.targetUnitId));
        put(o, "impactSpell", jbool(e.impactSpell));
        put(o, "impactSound", jnum(e.impactSound));
        put(o, "impactRain", jbool(e.impactRain));
        put(o, "impactArea", jbool(e.impactArea));
        put(o, "impactForce", jnum(e.impactForce));
        put(o, "impactOwner", jnum(e.impactOwner));
        put(o, "impactBy", jnum(e.impactBy));
        put(o, "impactBuilding", jbool(e.impactBuilding));
        put(o, "impactBuildingId", jnum(e.impactBuildingId));
        put(o, "impactBuildingDamage", jnum(e.impactBuildingDamage));
        effects.arr.push_back(std::move(o));
    }
    put(payload, "effects", std::move(effects));

    // Разведанная область тумана: компактная строка '0'/'1'.
    if (fog && fog->subWidth > 0 && fog->subHeight > 0 &&
        fog->seen.size() == std::size_t(fog->subWidth) *
                                std::size_t(fog->subHeight)) {
        std::string mask;
        mask.reserve(fog->seen.size());
        for (std::uint8_t v : fog->seen)
            mask.push_back(v != 0 ? '1' : '0');
        json::Value fogObj = jobj();
        put(fogObj, "subWidth", jnum(fog->subWidth));
        put(fogObj, "subHeight", jnum(fog->subHeight));
        put(fogObj, "seen", jstr(std::move(mask)));
        put(payload, "fog", std::move(fogObj));
    }

    // Контрольные группы отрядов (10 слотов: клавиши 1..9, 0).
    if (groups) {
        json::Value groupsArr = jarr();
        for (int g = 0; g < 10; ++g) {
            json::Value slot = jarr();
            for (int id : groups[g]) slot.arr.push_back(jnum(id));
            groupsArr.arr.push_back(std::move(slot));
        }
        put(payload, "groups", std::move(groupsArr));
    }

    const std::string body = json::dump(payload);
    json::Value root = jobj();
    put(root, "format", jstr("blackraven.save/1"));
    put(root, "crc", jnum(double(crc32(body))));
    put(root, "payload", std::move(payload));

    std::FILE* f = br::openFileUtf8(path, "wb");
    if (!f) return "не записать " + path;
    const std::string text = json::dump(root);
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    return {};
}

std::string loadGame(SimState& state, Content& content,
                     const std::string& path, FogState* fog,
                     std::vector<int>* groups) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return path + ": " + err;
    const json::Value* payload = field(root, "payload");
    if (!payload) return path + ": нет payload";
    const std::uint32_t crc =
        std::uint32_t(getNum(root, "crc", 0.0));
    if (crc != crc32(json::dump(*payload)))
        return path + ": контрольная сумма не совпала (файл повреждён)";

    // Метаданные уровня до пересборки карты и зданий.
    if (const json::Value* lvl = field(*payload, "level");
        lvl && lvl->isObject()) {
        content.levelFile.valid =
            getBool(*lvl, "valid", content.levelFile.valid);
        content.levelFile.fromJson =
            getBool(*lvl, "fromJson", content.levelFile.fromJson);
        if (const json::Value* v = field(*lvl, "name"))
            content.levelFile.name = v->asString(content.levelFile.name);
        if (const json::Value* v = field(*lvl, "campaign"))
            content.levelFile.campaign =
                v->asString(content.levelFile.campaign);
        content.levelFile.number =
            getInt(*lvl, "number", content.levelFile.number);
        content.levelFile.master =
            getInt(*lvl, "master", content.levelFile.master);
        content.levelFile.mapType =
            getInt(*lvl, "mapType", content.levelFile.mapType);
        content.levelFile.biome =
            getInt(*lvl, "biome", content.levelFile.biome);
        content.levelFile.music =
            getInt(*lvl, "music", content.levelFile.music);
        if (const json::Value* v = field(*lvl, "endCondition")) {
            content.levelFile.endCondition = v->asString();
            content.levelFile.end =
                parseEndCondition(content.levelFile.endCondition);
        }

        // Синхронизируем набор тайлов и рамки зданий под биом сохранения.
        const int biome =
            (content.levelFile.biome >= 1 && content.levelFile.biome <= 4)
                ? content.levelFile.biome
                : 1;
        const std::string nextTsId =
            "w" + std::to_string(biome) + "land";
        if (content.tilesetId != nextTsId) {
            content.tilesetId = nextTsId;
            const std::string tsPath = resolveAsset(
                content.manifest, "tileset_w" + std::to_string(biome));
            if (!tsPath.empty() && assetExists(tsPath)) {
                loadTileset(tsPath, content.tiles);
                content.tilesetPath = tsPath;
            }
            const char* colorAsset =
                (biome == 1) ? "tileset_w1_color"
                : (biome == 2) ? "tileset_w2_color"
                : (biome == 3) ? "tileset_w3_color"
                               : "tileset_w4_color";
            const std::string colorPath =
                resolveAsset(content.manifest, colorAsset);
            content.tilesetColorPath =
                (!colorPath.empty() && assetExists(colorPath)) ? colorPath
                                                               : std::string();
            std::string rectsPath = content.tileRectsPath;
            if (rectsPath.empty())
                rectsPath = resolveAsset(content.manifest, "tile_rects");
            if (!rectsPath.empty() && assetExists(rectsPath)) {
                content.tileRectsPath = rectsPath;
                loadTileRects(rectsPath, content.tilesetId,
                              content.tileRects);
            }
            const std::string fp =
                resolveAsset(content.manifest, "building_frames");
            if (!fp.empty() && assetExists(fp))
                loadBuildingFrames(fp, content.tilesetId,
                                   content.buildingFrames);
        }
    }

    const json::Value* mapJson = field(*payload, "map");
    if (!mapJson) return path + ": нет карты";
    const int w = getInt(*mapJson, "width", 0);
    const int h = getInt(*mapJson, "height", 0);
    if (w < 8 || h < 8 || w > 256 || h > 256) return path + ": плохой размер карты";
    const json::Value* tiles = field(*mapJson, "tiles");
    if (!tiles || int(tiles->items().size()) != w * h)
        return path + ": тайлы не совпадают с размером";
    content.map.width = std::uint16_t(w);
    content.map.height = std::uint16_t(h);
    content.map.tiles.resize(std::size_t(w) * std::size_t(h));
    for (int i = 0; i < w * h; ++i)
        content.map.tiles[std::size_t(i)] =
            std::uint8_t(tiles->items()[std::size_t(i)].asInt(0));
    content.map.mineStocks.clear();
    if (const json::Value* mines = field(*mapJson, "mines")) {
        for (const json::Value& m : mines->items()) {
            MineStock stock;
            stock.x = getInt(m, "x");
            stock.y = getInt(m, "y");
            stock.trips = getInt(m, "trips", 100);
            content.map.mineStocks.push_back(stock);
        }
    }

    // Карта изменилась (пни, новые здания) — пересобираем блоки и сетку.
    content.buildings = collectBuildings(content.map, &content.buildingMask);

    state = SimState{};
    state.valid = true;
    state.tick = getInt(*payload, "tick");
    state.rng = std::uint32_t(getNum(*payload, "rng", 1.0));
    if (state.rng == 0) state.rng = 1;
    state.nextUnitId = getInt(*payload, "nextUnit");
    state.nextBuildingId = getInt(*payload, "nextBuilding");
    state.outcome = MissionOutcome(getInt(*payload, "outcome", 0));
    state.playerSide = getInt(*payload, "playerSide", content.mission.human);
    state.aiEnabled = getInt(*payload, "aiEnabled", 0);
    state.aiDifficult = getInt(*payload, "aiDifficult", 0);
    state.aiUpgradeCounter = getInt(*payload, "aiUpgradeCounter", 0);
    state.aiWaveTimer = getInt(*payload, "aiWaveTimer");
    state.aiWaveSize = getInt(*payload, "aiWaveSize");
    state.aiAlert = getInt(*payload, "aiAlert");
    state.waveActivated = getBool(*payload, "waveActivated", false);
    state.waveActivationOffset =
        getInt(*payload, "waveActivationOffset", 0);
    state.timedAssault = getBool(*payload, "timedAssault", false);
    state.bossPatched = getBool(*payload, "bossPatched", false);
    state.caveHeroSeen = getBool(*payload, "caveHeroSeen", false);
    state.aiRallyX = getInt(*payload, "aiRallyX", -1);
    state.aiRallyY = getInt(*payload, "aiRallyY", -1);
    state.aiWaveRemaining = getInt(*payload, "aiWaveRemaining", 0);
    state.aiWaveUnitType = getInt(*payload, "aiWaveUnitType", -1);
    state.aiTargetUnitId = getInt(*payload, "aiTargetUnit", -1);
    state.aiTargetBuildingId = getInt(*payload, "aiTargetBuilding", -1);
    state.enemiesAtStart = getInt(*payload, "enemiesAtStart");
    state.endCondition = EndCondition(getInt(*payload, "endCondition", 0));
    state.revealX = getInt(*payload, "revealX", -1);
    state.revealY = getInt(*payload, "revealY", -1);
    state.revealRadius = getInt(*payload, "revealRadius");
    state.revealTicks = getInt(*payload, "revealTicks");
    state.grid = makePathGrid(content.map, content.terrain);
    state.corpses = content.corpses;
    state.zones = content.map.zones;
    state.triggers = content.map.triggers;
    state.researchTicks.assign(14, 0);

    if (const json::Value* units = field(*payload, "units")) {
        for (const json::Value& o : units->items()) {
            UnitState u;
            u.id = getInt(o, "id");
            u.type = getInt(o, "type");
            u.owner = getInt(o, "owner");
            u.x = getInt(o, "x");
            u.y = getInt(o, "y");
            u.direction = getInt(o, "dir");
            u.hp = getInt(o, "hp");
            u.defense = getInt(o, "def");
            u.mana = getInt(o, "mana");
            u.action = UnitAction(getInt(o, "action", 0));
            u.timer = getInt(o, "timer");
            u.targetId = getInt(o, "target", -1);
            u.targetBuildingId = getInt(o, "targetBuilding", -1);
            u.attackCellX = getInt(o, "attackCellX", -1);
            u.attackCellY = getInt(o, "attackCellY", -1);
            u.attackPhase = getInt(o, "phase");
            u.attackTicksLeft = getInt(o, "phaseTicks");
            u.retaliateId = getInt(o, "retaliate", -1);
            u.raiseTargetId = getInt(o, "raise", -1);
            u.idleStepsLeft = getInt(o, "idleSteps");
            u.idlePause = getInt(o, "idlePause");
            u.idleStep = getInt(o, "idleStep");
            u.idleStepDelay = getInt(o, "idleDelay");
            u.corpseView = getInt(o, "corpseView", -1);
            u.corpseTicks = getInt(o, "corpseTicks");
            u.level = getInt(o, "level");
            u.alive = getBool(o, "alive", true);
            u.targetX = getInt(o, "tx", -1);
            u.targetY = getInt(o, "ty", -1);
            if (const json::Value* p = field(o, "path"))
                for (const json::Value& c : p->items())
                    u.path.push_back(c.asInt());
            u.pathIndex = getInt(o, "pathIndex");
            u.stuckTicks = getInt(o, "stuck");
            u.harvestPhase = getInt(o, "harvestPhase");
            u.harvestX = getInt(o, "harvestX", -1);
            u.harvestY = getInt(o, "harvestY", -1);
            u.harvestOriginX = getInt(o, "harvestOriginX", u.harvestX);
            u.harvestOriginY = getInt(o, "harvestOriginY", u.harvestY);
            u.mineEnterX = getInt(o, "mineEnterX", -1);
            u.mineEnterY = getInt(o, "mineEnterY", -1);
            u.harvestMine = getBool(o, "harvestMine");
            u.harvestTimer = getInt(o, "harvestTimer");
            u.carryKind = getInt(o, "carryKind", -1);
            u.carryAmount = getInt(o, "carryAmount");
            u.baseType = getInt(o, "baseType", -1);
            u.inside = getBool(o, "inside");
            u.buildType = getInt(o, "buildType", -1);
            u.buildTicksLeft = getInt(o, "buildTicks");
            u.buildId = getInt(o, "buildId", -1);
            u.repairBuildingId = getInt(o, "repairBuilding", -1);
            u.stashedCarryType = getInt(o, "stashedCarryType", -1);
            u.stashedCarryKind = getInt(o, "stashedCarryKind", -1);
            u.stashedCarryAmount = getInt(o, "stashedCarryAmount", 0);
            u.stashedHarvestX = getInt(o, "stashedHarvestX", -1);
            u.stashedHarvestY = getInt(o, "stashedHarvestY", -1);
            u.stashedHarvestOriginX =
                getInt(o, "stashedHarvestOriginX", -1);
            u.stashedHarvestOriginY =
                getInt(o, "stashedHarvestOriginY", -1);
            u.stashedHarvestMine =
                getBool(o, "stashedHarvestMine", false);
            u.stashedCarryType = getInt(o, "stashedCarryType", -1);
            u.stashedCarryKind = getInt(o, "stashedCarryKind", -1);
            u.stashedCarryAmount = getInt(o, "stashedCarryAmount", 0);
            u.stashedHarvestX = getInt(o, "stashedHarvestX", -1);
            u.stashedHarvestY = getInt(o, "stashedHarvestY", -1);
            u.stashedHarvestOriginX =
                getInt(o, "stashedHarvestOriginX", -1);
            u.stashedHarvestOriginY =
                getInt(o, "stashedHarvestOriginY", -1);
            u.stashedHarvestMine =
                getBool(o, "stashedHarvestMine", false);
            u.aiRole = AiRole(getInt(o, "aiRole", int(AiRole::Guard)));
            u.homeX = getInt(o, "homeX", -1);
            u.homeY = getInt(o, "homeY", -1);
            u.invulnTicks = getInt(o, "invuln");
            u.auraTicks = getInt(o, "aura");
            u.auraOwner = getInt(o, "auraOwner", -1);
            u.summoned = getBool(o, "summoned");
            state.units.push_back(u);
        }
    }

    if (const json::Value* list = field(*payload, "buildings")) {
        for (const json::Value& o : list->items()) {
            BuildingState b;
            b.id = getInt(o, "id");
            b.type = getInt(o, "type");
            b.owner = getInt(o, "owner");
            b.cx = getInt(o, "cx");
            b.cy = getInt(o, "cy");
            b.size = getInt(o, "size", 3);
            b.hp = getInt(o, "hp");
            b.buildProgress = getInt(o, "progress");
            b.stock = getInt(o, "stock");
            b.produceType = getInt(o, "produceType", -1);
            b.produceTicksLeft = getInt(o, "produceTicks");
            if (const json::Value* q = field(o, "queue"))
                for (const json::Value& t : q->items())
                    b.queue.push_back(t.asInt());
            b.alive = getBool(o, "alive", true);
            state.buildings.push_back(b);
        }
    }

    // Восстанавливаем очередь разрушенных зданий (для сейвов до руин).
    if (const json::Value* razed = field(*payload, "razed")) {
        for (const json::Value& o : razed->items()) {
            BuildingState b;
            b.id = getInt(o, "id");
            b.type = getInt(o, "type");
            b.owner = getInt(o, "owner");
            b.cx = getInt(o, "cx");
            b.cy = getInt(o, "cy");
            b.size = getInt(o, "size", 3);
            b.hp = getInt(o, "hp");
            b.buildProgress = getInt(o, "progress");
            b.stock = getInt(o, "stock");
            b.alive = false;
            state.razedBuildings.push_back(b);
        }
    }

    // Клетки живых зданий блокируем явно: недостроенное здание могло ещё
    // не иметь тайлов в карте, а после загрузки оно должно быть препятствием.
    for (const BuildingState& b : state.buildings) {
        if (!b.alive) continue;
        const int lo = -1;
        const int hi = (b.size >= 3) ? 1 : 0;
        for (int dy = lo; dy <= hi; ++dy)
            for (int dx = lo; dx <= hi; ++dx) {
                const int gx = b.cx + dx;
                const int gy = b.cy + dy;
                if (gx >= 0 && gy >= 0 && gx < state.grid.width &&
                    gy < state.grid.height)
                    state.grid.blocked[std::size_t(gy) *
                                           std::size_t(state.grid.width) +
                                       std::size_t(gx)] = 1;
            }
    }

    state.pools.clear();
    for (int i = 0; i < 2; ++i) state.pools.emplace_back(content.resources, 2);
    if (const json::Value* pools = field(*payload, "pools")) {
        for (std::size_t side = 0;
             side < pools->items().size() && side < state.pools.size(); ++side) {
            const json::Value& amounts = pools->items()[side];
            for (std::size_t k = 0; k < amounts.items().size(); ++k)
                state.pools[side].add(int(side), int(k),
                                      amounts.items()[k].asInt(0));
        }
    }

    if (const json::Value* research = field(*payload, "research")) {
        for (int side = 0; side < 2 && side < int(research->items().size());
             ++side) {
            const json::Value& s = research->items()[std::size_t(side)];
            const int v[7] = {
                s.items().size() > 0 ? s.items()[0].asInt() : 0,
                s.items().size() > 1 ? s.items()[1].asInt() : 0,
                s.items().size() > 2 ? s.items()[2].asInt() : 0,
                s.items().size() > 3 ? s.items()[3].asInt() : 0,
                s.items().size() > 4 ? s.items()[4].asInt() : 0,
                s.items().size() > 5 ? s.items()[5].asInt() : 0,
                s.items().size() > 6 ? s.items()[6].asInt() : 0};
            // Восстанавливаем по именам полей в порядке сериализации:
            // archer, blade, shield, horse, cleric, wizard, development.
            SideResearch& r = state.research[side];
            r.archer = v[0];
            r.blade = v[1];
            r.shield = v[2];
            r.horse = v[3];
            r.cleric = v[4];
            r.wizard = v[5];
            r.development = v[6];
        }
    }
    if (const json::Value* rt = field(*payload, "researchTicks")) {
        state.researchTicks.clear();
        for (const json::Value& v : rt->items())
            state.researchTicks.push_back(v.asInt());
        state.researchTicks.resize(14, 0);
    }
    if (const json::Value* tr = field(*payload, "triggers")) {
        for (std::size_t i = 0;
             i < tr->items().size() && i < state.triggers.size(); ++i)
            state.triggers[i].fired = tr->items()[i].asBool(false);
    }
    if (const json::Value* sf = field(*payload, "spellFields")) {
        for (const json::Value& o : sf->items()) {
            SpellField f;
            f.x = getInt(o, "x");
            f.y = getInt(o, "y");
            f.radius = getInt(o, "radius");
            f.damage = getInt(o, "damage");
            f.damageRandom = getInt(o, "rnd");
            f.period = getInt(o, "period", 1);
            f.ticks = getInt(o, "ticks");
            f.owner = getInt(o, "owner");
            f.spell = getInt(o, "spell");
            f.drops = getInt(o, "drops", 4);
            f.vx = getInt(o, "vx", 0);
            f.vy = getInt(o, "vy", 0);
            state.spellFields.push_back(f);
        }
    }
    if (const json::Value* wh = field(*payload, "wallHits")) {
        for (const json::Value& item : wh->items())
            state.wallHits.emplace_back(getInt(item, "cell"),
                                        getInt(item, "hits"));
    }
    if (const json::Value* ef = field(*payload, "effects")) {
        for (const json::Value& o : ef->items()) {
            ShotEffect e;
            e.sprite = getInt(o, "sprite", -1);
            e.frame = getInt(o, "frame");
            e.x0 = getInt(o, "x0");
            e.y0 = getInt(o, "y0");
            e.x1 = getInt(o, "x1");
            e.y1 = getInt(o, "y1");
            e.ticks = getInt(o, "ticks");
            e.duration = getInt(o, "duration", 8);
            e.impactSprite = getInt(o, "impactSprite", -1);
            e.isImpact = getBool(o, "isImpact", false);
            e.direction = getInt(o, "direction");
            e.directional = getBool(o, "directional", false);
            e.impactUnit = getBool(o, "impactUnit", false);
            e.targetUnitId = getInt(o, "targetUnitId", -1);
            e.impactSpell = getBool(o, "impactSpell", false);
            e.impactSound = getInt(o, "impactSound", -1);
            e.impactRain = getBool(o, "impactRain", false);
            e.impactArea = getBool(o, "impactArea", false);
            e.impactForce = getInt(o, "impactForce");
            e.impactOwner = getInt(o, "impactOwner");
            e.impactBy = getInt(o, "impactBy", -1);
            e.impactBuilding = getBool(o, "impactBuilding", false);
            e.impactBuildingId = getInt(o, "impactBuildingId", -1);
            e.impactBuildingDamage =
                getInt(o, "impactBuildingDamage");
            state.effects.push_back(e);
        }
    }
    state.rebuildOccupancy();

    // Туман войны: текущий обзор + ранее разведанные подклетки.
    if (fog) {
        initFog(*fog, int(content.map.width), int(content.map.height));
        updateFog(*fog, state, content.rules, state.playerSide);
        if (const json::Value* fogObj = field(*payload, "fog");
            fogObj && fogObj->isObject()) {
            const int sw = getInt(*fogObj, "subWidth", 0);
            const int sh = getInt(*fogObj, "subHeight", 0);
            const json::Value* seenVal = field(*fogObj, "seen");
            if (sw == fog->subWidth && sh == fog->subHeight && seenVal) {
                const std::string mask = seenVal->asString();
                for (std::size_t i = 0;
                     i < mask.size() && i < fog->seen.size(); ++i) {
                    if (mask[i] == '1') fog->seen[i] = 1;
                }
            }
        }
    }

    // Контрольные группы: только живые существующие юниты.
    if (groups) {
        for (int g = 0; g < 10; ++g) groups[g].clear();
        if (const json::Value* groupsArr = field(*payload, "groups");
            groupsArr && groupsArr->isArray()) {
            const auto& slots = groupsArr->items();
            for (int g = 0; g < 10 && std::size_t(g) < slots.size(); ++g) {
                if (!slots[std::size_t(g)].isArray()) continue;
                for (const json::Value& item :
                     slots[std::size_t(g)].items()) {
                    const int id = item.asInt(-1);
                    const UnitState* u = state.findUnit(id);
                    if (u && u->alive) groups[g].push_back(id);
                }
            }
        }
    }
    return {};
}

namespace {

constexpr const char* kQuickMetaPath = "quicksave_meta.json";

std::string quickSavePath(int slotIdx) {
    return "quicksave_" + std::to_string((slotIdx & 1) + 1) + ".json";
}

int readLastQuickSlot() {
    json::Value root;
    std::string err;
    if (json::parseFile(kQuickMetaPath, root, err) && root.isObject()) {
        const int slot = getInt(root, "last_slot", -1);
        if (slot == 0 || slot == 1) return slot;
    }
    int bestSlot = -1;
    int bestTick = -1;
    for (int i = 0; i < kQuickSaveSlots; ++i) {
        const std::string p = quickSavePath(i);
        if (!fileExistsUtf8(p)) continue;
        json::Value r;
        if (json::parseFile(p, r, err)) {
            if (const json::Value* pl = field(r, "payload")) {
                const int t = getInt(*pl, "tick", 0);
                if (t >= bestTick) {
                    bestTick = t;
                    bestSlot = i;
                }
            }
        }
    }
    return bestSlot;
}

void writeLastQuickSlot(int slotIdx) {
    std::FILE* f = openFileUtf8(kQuickMetaPath, "wb");
    if (!f) return;
    const std::string text =
        "{\n  \"last_slot\": " + std::to_string(slotIdx & 1) + "\n}\n";
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}

void fillSlotSummary(SaveSlotInfo& info, const std::string& prefix) {
    info.exists = fileExistsUtf8(info.path);
    if (!info.exists) {
        info.title = prefix + ": [пусто]";
        return;
    }
    json::Value root;
    std::string err;
    if (json::parseFile(info.path, root, err)) {
        if (const json::Value* pl = field(root, "payload")) {
            info.tick = getInt(*pl, "tick", 0);
            std::string lvlName;
            if (const json::Value* lv = field(*pl, "level")) {
                if (const json::Value* nm = field(*lv, "name"))
                    lvlName = nm->asString();
            }
            info.title = prefix + ": " +
                         (lvlName.empty() ? info.path : lvlName) +
                         " (тик " + std::to_string(info.tick) + ")";
            return;
        }
    }
    info.title = prefix + ": " + info.path;
}

}  // namespace

std::string mainSavePath(int index) {
    const int clamped =
        (index < 0) ? 0 : (index >= kMainSaveSlots ? kMainSaveSlots - 1 : index);
    return "save_slot" + std::to_string(clamped + 1) + ".json";
}

std::string quickSaveRotate(const SimState& state, const Content& content,
                            const FogState* fog,
                            const std::vector<int>* groups,
                            std::string* outUsedPath) {
    const int last = readLastQuickSlot();
    const int next = (last < 0) ? 0 : ((last + 1) % kQuickSaveSlots);
    const std::string target = quickSavePath(next);
    const std::string err = saveGame(state, content, target, fog, groups);
    if (err.empty()) {
        writeLastQuickSlot(next);
        if (outUsedPath) *outUsedPath = target;
    }
    return err;
}

std::string quickLoadLatest(SimState& state, Content& content, FogState* fog,
                            std::vector<int>* groups,
                            std::string* outUsedPath) {
    const int last = readLastQuickSlot();
    if (last >= 0 && fileExistsUtf8(quickSavePath(last))) {
        const std::string target = quickSavePath(last);
        if (outUsedPath) *outUsedPath = target;
        return loadGame(state, content, target, fog, groups);
    }
    for (int i = 0; i < kQuickSaveSlots; ++i) {
        const std::string p = quickSavePath(i);
        if (fileExistsUtf8(p)) {
            if (outUsedPath) *outUsedPath = p;
            return loadGame(state, content, p, fog, groups);
        }
    }
    return "нет быстрых сохранений";
}

std::vector<SaveSlotInfo> listSaveSlots() {
    std::vector<SaveSlotInfo> out;
    out.reserve(kQuickSaveSlots + kMainSaveSlots);
    const int latestQuick = readLastQuickSlot();
    for (int i = 0; i < kQuickSaveSlots; ++i) {
        SaveSlotInfo info;
        info.path = quickSavePath(i);
        info.isQuick = true;
        info.isLatestQuick = (i == latestQuick);
        fillSlotSummary(info, "Быстрый " + std::to_string(i + 1));
        if (info.exists && info.isLatestQuick) info.title += " [последний]";
        out.push_back(std::move(info));
    }
    for (int i = 0; i < kMainSaveSlots; ++i) {
        SaveSlotInfo info;
        info.path = mainSavePath(i);
        info.isQuick = false;
        fillSlotSummary(info, "Слот " + std::to_string(i + 1));
        out.push_back(std::move(info));
    }
    return out;
}

}  // namespace data
}  // namespace br
