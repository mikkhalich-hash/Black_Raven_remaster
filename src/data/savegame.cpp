// data/savegame — сохранение и загрузка: реализация.
#include "data/savegame.h"

#include <cstdio>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/file_io.h"
#include "core/group.h"
#include "core/json.h"
#include "core/load_util.h"
#include "core/map.h"
#include "core/level.h"
#include "core/mission.h"
#include "core/path.h"
#include "core/resources.h"
#include "core/tile_rects.h"
#include "data/level_json.h"
#include "data/savegame_codec.h"

namespace br {
namespace data {

using namespace detail;

namespace {

// Верхняя граница id/счётчиков, которую сейв может задать до выделения
// индексных массивов. Штатные миссии и близко не достигают миллиона id;
// без границы один неверный nextUnit приводил к vector::assign на ~8 ГиБ.
constexpr int kMaxSaveEntityId = 1'000'000;

std::filesystem::path utf8Path(const std::string& path) {
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(path.c_str())));
}

std::uint32_t crc32Of(const std::string& data) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char c : data) {
        crc ^= c;
        for (int k = 0; k < 8; ++k)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

}  // namespace

std::uint32_t crc32(const std::string& data) { return crc32Of(data); }

tl::expected<void, LoadError> validateSaveEnvelope(const json::Value& root,
                                                   const std::string& path) {
    const json::Value* fmt = field(root, "format");
    const std::string version = fmt ? fmt->asString() : std::string();
    if (version != kSaveFormatV1 && version != kSaveFormatV2) {
        return tl::unexpected(LoadError{
            LoadError::Code::Unsupported, path, "format",
            "неподдерживаемый формат сохранения"});
    }
    const json::Value* payload = field(root, "payload");
    if (!payload) {
        return tl::unexpected(LoadError{LoadError::Code::ParseError, path,
                                        "payload", "нет payload"});
    }
    const std::uint32_t crc = std::uint32_t(getNum(root, "crc", 0.0));
    if (crc != crc32Of(json::dump(*payload))) {
        return tl::unexpected(LoadError{
            LoadError::Code::InvalidData, path, "crc",
            "контрольная сумма не совпала (файл повреждён)"});
    }
    return {};
}

// v1 -> v2: пока структура payload не менялась; хук для будущих полей.
void migrateSavePayload(json::Value& /*payload*/, int /*fromVersion*/) {}

tl::expected<void, LoadError> saveGame(const SimState& state,
                                       const Content& content,
                                       const std::string& path,
                                       const FogState* fog,
                                       const std::vector<int>* groups,
                                       const std::string& screenshot) {
    json::Value payload = jobj();
    put(payload, "format", jstr(kSaveFormatV2));
    // Метаданные для списка сохранений: уровень, сторона, дата и миниатюра.
    {
        json::Value meta = jobj();
        put(meta, "levelName", jstr(content.levelFile.name));
        put(meta, "campaign", jstr(content.levelFile.campaign));
        put(meta, "levelNumber", jnum(content.levelFile.number));
        put(meta, "playerSide", jnum(state.playerSide));
        put(meta, "savedAt", jnum(double(std::time(nullptr))));
        put(meta, "screenshot", jstr(screenshot));
        // Путь исходной карты/уровня: нужен для «Начать с начала» после
        // загрузки сейва, особенно для произвольной .brmap-карты.
        put(meta, "mapPath", jstr(content.mapPath));
        put(payload, "meta", std::move(meta));
    }
    put(payload, "tick", jnum(state.tick));
    put(payload, "rng", jnum(state.rng));
    put(payload, "nextUnit", jnum(state.nextUnitId));
    put(payload, "nextBuilding", jnum(state.nextBuildingId));
    put(payload, "outcome", jnum(int(state.outcome)));
    put(payload, "playerSide", jnum(state.playerSide));
    put(payload, "aiEnabled", jnum(state.aiEnabled));
    put(payload, "aiDifficult", jnum(state.aiDifficult));
    put(payload, "aiLevTyp", jnum(state.aiLevTyp));
    put(payload, "waveActivated", jbool(state.waveActivated));
    put(payload, "waveActivationOffset", jnum(state.waveActivationOffset));
    put(payload, "timedAssault", jbool(state.timedAssault));
    put(payload, "bossPatched", jbool(state.bossPatched));
    put(payload, "caveHeroSeen", jbool(state.caveHeroSeen));
    // P5: состояние каждой AI-стороны. Старые ключи (aiWaveTimer и т.п.)
    // пишем зеркалом активной стороны — старые сборки смогут прочитать сейв.
    const AiState& activeAi = state.ai[state.aiSide()];
    put(payload, "aiUpgradeCounter", jnum(activeAi.upgradeCounter));
    put(payload, "aiWaveTimer", jnum(activeAi.waveTimer));
    put(payload, "aiWaveSize", jnum(activeAi.waveSize));
    put(payload, "aiAlert", jnum(activeAi.alert));
    put(payload, "aiRallyX", jnum(activeAi.rallyX));
    put(payload, "aiRallyY", jnum(activeAi.rallyY));
    put(payload, "aiWaveRemaining", jnum(activeAi.waveRemaining));
    put(payload, "aiWaveUnitType", jnum(activeAi.waveUnitType));
    put(payload, "aiWaveAwaitingPromotion",
        jbool(activeAi.waveAwaitingPromotion));
    put(payload, "aiTargetUnit", jnum(activeAi.targetUnitId));
    put(payload, "aiTargetBuilding", jnum(activeAi.targetBuildingId));
    for (int s = 0; s < 2; ++s) {
        const AiState& a = state.ai[s];
        const std::string p = "ai" + std::to_string(s);
        put(payload, (p + "UpgradeCounter").c_str(), jnum(a.upgradeCounter));
        put(payload, (p + "WaveTimer").c_str(), jnum(a.waveTimer));
        put(payload, (p + "WaveSize").c_str(), jnum(a.waveSize));
        put(payload, (p + "Alert").c_str(), jnum(a.alert));
        put(payload, (p + "RallyX").c_str(), jnum(a.rallyX));
        put(payload, (p + "RallyY").c_str(), jnum(a.rallyY));
        put(payload, (p + "WaveRemaining").c_str(), jnum(a.waveRemaining));
        put(payload, (p + "WaveUnitType").c_str(), jnum(a.waveUnitType));
        put(payload, (p + "WaveAwaitingPromotion").c_str(),
            jbool(a.waveAwaitingPromotion));
        put(payload, (p + "TargetUnit").c_str(), jnum(a.targetUnitId));
        put(payload, (p + "TargetBuilding").c_str(),
            jnum(a.targetBuildingId));
        put(payload, (p + "HarvestPercent").c_str(), jnum(a.harvestPercent));
        put(payload, (p + "AggressionPercent").c_str(),
            jnum(a.aggressionPercent));
        put(payload, (p + "StarvedTicks").c_str(), jnum(a.starvedTicks));
        put(payload, (p + "LastPurchaseTick").c_str(),
            jnum(a.lastPurchaseTick));
        put(payload, (p + "LastPurchaseType").c_str(),
            jnum(a.lastPurchaseType));
    }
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
        put(lvl, "master", jnum(static_cast<int>(content.levelFile.master)));
        put(lvl, "mapType", jnum(static_cast<int>(content.levelFile.mapType)));
        put(lvl, "biome", jnum(static_cast<int>(content.levelFile.biome)));
        put(lvl, "music", jnum(content.levelFile.music));
        put(lvl, "endCondition", jstr(content.levelFile.endCondition));
        put(payload, "level", std::move(lvl));
    }

    // Задание миссии. Без этого после загрузки сейва другой карты
    // F2/брифинг показывал бы briefingLines предыдущей миссии.
    {
        json::Value mission = jobj();
        put(mission, "id", jstr(content.mission.id));
        put(mission, "name", jstr(content.mission.name));
        put(mission, "human", jnum(content.mission.human));
        put(mission, "briefing", jstr(content.mission.briefing));
        json::Value lines = jarr();
        for (const std::string& line : content.mission.briefingLines)
            lines.arr.push_back(jstr(line));
        put(mission, "briefingLines", std::move(lines));
        put(payload, "mission", std::move(mission));
    }

    // Лимиты миссии пишем целиком: восстановление не должно зависеть от
    // того, доступен ли файл уровня, и не должно оставлять лимиты
    // предыдущей миссии (важно для .brmap, где номера уровня нет).
    {
        json::Value limits = jobj();
        put(limits, "valid", jbool(content.limits.valid));
        put(limits, "level", jnum(content.limits.level));
        put(limits, "master", jnum(content.limits.master));
        put(limits, "levMax", jnum(content.limits.levMax));
        put(limits, "lev1st", jnum(content.limits.lev1st));
        put(limits, "levDel", jnum(content.limits.levDel));
        put(limits, "levTyp", jnum(content.limits.levTyp));
        put(limits, "pntX", jnum(content.limits.pntX));
        put(limits, "pntY", jnum(content.limits.pntY));
        put(limits, "pntDel", jnum(content.limits.pntDel));
        put(limits, "pntTar", jnum(content.limits.pntTar));
        put(limits, "peonW", jnum(content.limits.peonW));
        put(limits, "peonWood", jnum(content.limits.peonWood));
        put(limits, "peonGold", jnum(content.limits.peonGold));
        json::Value sides = jarr();
        for (int i = 0; i < 2; ++i) {
            const SideLimits& s = content.limits.sides[i];
            json::Value o = jobj();
            put(o, "tower", jnum(s.tower));
            put(o, "archer", jnum(s.archer));
            put(o, "horse", jnum(s.horse));
            put(o, "shield", jnum(s.shield));
            put(o, "blade", jnum(s.blade));
            put(o, "maxCleric", jnum(s.maxCleric));
            put(o, "maxWizard", jnum(s.maxWizard));
            put(o, "maxB1", jnum(s.maxB1));
            put(o, "maxB2", jnum(s.maxB2));
            put(o, "wall", jnum(s.wall));
            sides.arr.push_back(std::move(o));
        }
        put(limits, "sides", std::move(sides));
        put(payload, "limits", std::move(limits));
    }

    json::Value map = jobj();
    put(map, "width", jnum(content.map.width));
    put(map, "height", jnum(content.map.height));
    json::Value tiles = jarr();
    for (std::uint16_t t : content.map.tiles) tiles.arr.push_back(jnum(t));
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
    for (const UnitState& u : state.units) units.arr.push_back(unitToJson(u));
    put(payload, "units", std::move(units));

    json::Value buildings = jarr();
    for (const BuildingState& b : state.buildings)
        buildings.arr.push_back(buildingToJson(b));
    put(payload, "buildings", std::move(buildings));

    json::Value razed = jarr();
    for (const BuildingState& b : state.razedBuildings)
        razed.arr.push_back(buildingToJson(b));
    put(payload, "razed", std::move(razed));

    json::Value pools = jarr();
    for (std::size_t side = 0; side < state.pools.size(); ++side) {
        json::Value sideArr = jarr();
        for (int k = 0; k < state.pools[side].kindCount(); ++k)
            sideArr.arr.push_back(
                jnum(state.pools[side].amount(int(side), k)));
        pools.arr.push_back(std::move(sideArr));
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

    // Триггеры: пишем и определение, и флаг срабатывания. Без определения
    // после загрузки fired-флаги применялись бы позиционно к триггерам
    // совсем другой карты (загруженной через --load без --map).
    json::Value triggers = jarr();
    for (const Trigger& t : state.triggers) {
        json::Value o = jobj();
        put(o, "id", jnum(t.id));
        put(o, "name", jstr(t.name));
        put(o, "when", jnum(double(int(t.when))));
        put(o, "zone", jnum(t.zone));
        put(o, "side", jnum(t.side));
        put(o, "count", jnum(t.count));
        put(o, "ticks", jnum(t.ticks));
        put(o, "then", jnum(double(int(t.then))));
        put(o, "text", jstr(t.text));
        put(o, "fired", jbool(t.fired));
        triggers.arr.push_back(std::move(o));
    }
    put(payload, "triggers", std::move(triggers));

    json::Value zones = jarr();
    for (const Zone& z : state.zones) {
        json::Value o = jobj();
        put(o, "id", jnum(z.id));
        put(o, "name", jstr(z.name));
        put(o, "x", jnum(z.x));
        put(o, "y", jnum(z.y));
        put(o, "w", jnum(z.w));
        put(o, "h", jnum(z.h));
        put(o, "side", jnum(z.side));
        zones.arr.push_back(std::move(o));
    }
    put(payload, "zones", std::move(zones));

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
        put(o, "px", jnum(f.px));
        put(o, "py", jnum(f.py));
        put(o, "pvx", jnum(f.pvx));
        put(o, "pvy", jnum(f.pvy));
        put(o, "phase", jnum(f.phase));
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

    json::Value buildHelperFrac = jarr();
    for (const auto& kv : state.buildHelperFrac) {
        json::Value item = jobj();
        put(item, "id", jnum(kv.first));
        put(item, "frac", jnum(kv.second));
        buildHelperFrac.arr.push_back(std::move(item));
    }
    put(payload, "buildHelperFrac", std::move(buildHelperFrac));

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
    put(root, "format", jstr(kSaveFormatV2));
    put(root, "crc", jnum(double(crc32Of(body))));
    put(root, "payload", std::move(payload));

    // Каталог сейвов (saves/) создаётся при первой записи, как и любой
    // отсутствующий родительский каталог явного --save.
    {
        const std::filesystem::path filePath = utf8Path(path);
        if (filePath.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(filePath.parent_path(), ec);
            if (ec) {
                return tl::unexpected(LoadError{
                    LoadError::Code::IoError, path, {},
                    "не создать каталог для файла сейва"});
            }
        }
    }

    const std::string text = json::dump(root);
    // Пишем во временный файл и заменяем слот атомарно: ошибка диска или
    // обрыв процесса не должны уничтожать прежнее хорошее сохранение.
    if (!writeFileAtomicallyUtf8(path, text)) {
        return tl::unexpected(LoadError{LoadError::Code::IoError, path, {},
                                         "не записать файл сейва"});
    }
    return {};
}

tl::expected<void, LoadError> loadGame(SimState& outState,
                                       Content& outContent,
                                       const std::string& path,
                                       FogState* fog,
                                       std::vector<int>* groups) {
    SimState state;
    Content content = outContent;

    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        return tl::unexpected(LoadError{LoadError::Code::InvalidData,
                                        path, {}, std::move(msg)});
    };

    auto loadedRoot = loadJsonFile(path);
    if (!loadedRoot) return tl::unexpected(loadedRoot.error());
    const json::Value& root = *loadedRoot;
    auto envelope = validateSaveEnvelope(root, path);
    if (!envelope) return tl::unexpected(envelope.error());

    const json::Value* fmt = field(root, "format");
    const std::string version = fmt ? fmt->asString() : std::string();
    json::Value migrated;
    const json::Value* payload = field(root, "payload");
    if (version == kSaveFormatV1) {
        migrated = *payload;
        migrateSavePayload(migrated, 1);
        payload = &migrated;
    }

    // Форму карты проверяем ДО того, как менять content: ниже перезаписываются
    // метаданные уровня, лимиты и тайлсет, а разбор карты идёт уже после них.
    // CRC — проверка целостности, а не формата, поэтому структурно неверный,
    // но целый файл иначе оставлял бы content от чужой миссии при старом
    // SimState.
    {
        const json::Value* mapJson = field(*payload, "map");
        if (!mapJson) return bad(path + ": нет карты");
        const int w = getInt(*mapJson, "width", 0);
        const int h = getInt(*mapJson, "height", 0);
        if (w < 8 || h < 8 || w > 256 || h > 256)
            return bad(path + ": плохой размер карты");
        const json::Value* tiles = field(*mapJson, "tiles");
        if (!tiles || int(tiles->items().size()) != w * h)
            return bad(path + ": тайлы не совпадают с размером");
        // Тайлы пишутся в map.tiles как uint16_t: диапазон проверяем здесь же,
        // иначе -1 стал бы 65535, а 70000 — 4464.
        for (const json::Value& t : tiles->items()) {
            const int v = t.asInt(-1);
            if (v < 0 || v > 65535) return bad(path + ": тайл вне 0..65535");
        }
    }

    // Путь исходной карты из сейва (новые сейвы). Нужен для рестарта:
    // content.mapPath не меняется при loadGame, поэтому без этого поля
    // «Начать с начала» после загрузки сейва другой карты открыл бы не ту.
    bool mapPathFromSave = false;
    if (const json::Value* meta = field(*payload, "meta");
        meta && meta->isObject()) {
        if (const json::Value* mp = field(*meta, "mapPath")) {
            const std::string savedPath = mp->asString();
            if (!savedPath.empty()) {
                content.mapPath = savedPath;
                // levelFile.path не перезаписывается loadGame: без синхронизации
                // «Начать с начала» после загрузки сейва брал бы путь
                // предыдущей карты (см. main.cpp, needReload).
                content.levelFile.path = savedPath;
                mapPathFromSave = true;
            }
        }
    }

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
        content.levelFile.master = static_cast<Side>(
            getInt(*lvl, "master", static_cast<int>(content.levelFile.master)));
        content.levelFile.mapType = static_cast<MapType>(
            getInt(*lvl, "mapType", static_cast<int>(content.levelFile.mapType)));
        content.levelFile.biome = static_cast<Biome>(
            getInt(*lvl, "biome", static_cast<int>(content.levelFile.biome)));
        content.levelFile.music =
            getInt(*lvl, "music", content.levelFile.music);
        if (const json::Value* v = field(*lvl, "endCondition")) {
            content.levelFile.endCondition = v->asString();
            content.levelFile.end =
                parseEndCondition(content.levelFile.endCondition);
        }

        // Лимиты миссии: в новых сейвах они сохранены целиком, поэтому
        // восстанавливаются напрямую — без повторного разбора файла уровня
        // и без риска оставить ограничения предыдущей миссии.
        if (const json::Value* limits = field(*payload, "limits")) {
            LevelLimits fresh;
            fresh.valid = getBool(*limits, "valid", false);
            fresh.level = getInt(*limits, "level", fresh.level);
            fresh.master = getInt(*limits, "master", fresh.master);
            fresh.levMax = getInt(*limits, "levMax", fresh.levMax);
            fresh.lev1st = getInt(*limits, "lev1st", fresh.lev1st);
            fresh.levDel = getInt(*limits, "levDel", fresh.levDel);
            fresh.levTyp = getInt(*limits, "levTyp", fresh.levTyp);
            fresh.pntX = getInt(*limits, "pntX", fresh.pntX);
            fresh.pntY = getInt(*limits, "pntY", fresh.pntY);
            fresh.pntDel = getInt(*limits, "pntDel", fresh.pntDel);
            fresh.pntTar = getInt(*limits, "pntTar", fresh.pntTar);
            fresh.peonW = getInt(*limits, "peonW", fresh.peonW);
            // Старые сейвы знают только peonW — из него получаем лес.
            fresh.peonWood = getInt(
                *limits, "peonWood",
                fresh.peonW > 0 ? fresh.peonW : fresh.peonWood);
            fresh.peonGold = getInt(*limits, "peonGold", fresh.peonGold);
            if (const json::Value* sides = field(*limits, "sides")) {
                for (int i = 0; i < 2 && i < int(sides->items().size()); ++i) {
                    const json::Value& o = sides->items()[std::size_t(i)];
                    SideLimits& s = fresh.sides[i];
                    s.tower = getInt(o, "tower", s.tower);
                    s.archer = getInt(o, "archer", s.archer);
                    s.horse = getInt(o, "horse", s.horse);
                    s.shield = getInt(o, "shield", s.shield);
                    s.blade = getInt(o, "blade", s.blade);
                    s.maxCleric = getInt(o, "maxCleric", s.maxCleric);
                    s.maxWizard = getInt(o, "maxWizard", s.maxWizard);
                    s.maxB1 = getInt(o, "maxB1", s.maxB1);
                    s.maxB2 = getInt(o, "maxB2", s.maxB2);
                    s.wall = getInt(o, "wall", s.wall);
                }
            }
            content.limits = fresh;
        } else if (content.levelFile.fromJson &&
                   content.levelFile.number > 0) {
            // Старый сейв: лимитов нет, перечитываем файл уровня.
            const std::string lvlPath = levelPath(
                content.manifest, content.levelFile.campaign,
                content.levelFile.number);
            json::Value levelRoot;
            std::string levelErr;
            if (!lvlPath.empty() && assetExists(lvlPath) &&
                json::parseFile(lvlPath, levelRoot, levelErr)) {
                if (const json::Value* params =
                        levelRoot.find("params")) {
                    // В файле уровня может быть только общий набор
                    // hmaxB1/hmaxB2/hWALL. Загрузчик уровня подставляет из
                    // него k-поля (см. level_json.cpp), поэтому здесь
                    // повторяем то же правило: иначе после загрузки кунги
                    // теряют постройки, разрешённые миссией.
                    json::Value sides = *params;
                    auto addKFallback = [&sides](const char* kKey,
                                                 const char* hKey) {
                        if (sides.find(kKey)) return;
                        const json::Value* hv = sides.find(hKey);
                        const int value = hv ? hv->asInt(0) : 0;
                        sides.obj.push_back({kKey, jnum(double(value))});
                    };
                    addKFallback("kmaxB1", "hmaxB1");
                    addKFallback("kmaxB2", "hmaxB2");
                    addKFallback("kWALL", "hWALL");

                    LevelLimits freshLimits;
                    const std::string limitsJson =
                        "{\"sides\":" + json::dump(sides) + "}";
                    auto limR = loadLevelLimits(limitsJson);
        if (limR) freshLimits = *limR;
                        content.limits = freshLimits;
                }
            }
        }

        // Синхронизируем набор тайлов и рамки зданий под биом сохранения.
        const int biomeRaw = static_cast<int>(content.levelFile.biome);
        const int biome =
            (biomeRaw >= 1 && biomeRaw <= 4) ? biomeRaw : 1;
        const std::string nextTsId =
            "w" + std::to_string(biome) + "land";
        // resolveTile решает, превращать ли одиночный тайл 61..63 в 384,
        // по map.tilesetJson. При загрузке сейва в контент другого биома
        // строка иначе оставалась от старого набора (w4land и т.п.), и
        // двери подземелья W3 исчезали как «одиночный лес». Синхронизируем
        // её вместе с tilesetId/tileRects.
        json::Value ts = jobj();
        ts.obj.push_back({"id", jstr(nextTsId)});
        ts.obj.push_back({"file", jstr("tilesets/" + nextTsId + ".png")});
        content.map.tilesetJson = json::dump(ts);
        if (content.tilesetId != nextTsId) {
            content.tilesetId = nextTsId;
            const std::string tsPath = resolveAsset(
                content.manifest, "tileset_w" + std::to_string(biome));
            content.tilesetPath =
                (!tsPath.empty() && assetExists(tsPath)) ? tsPath
                                                         : std::string();
            std::string rectsPath = content.tileRectsPath;
            if (rectsPath.empty())
                rectsPath = resolveAsset(content.manifest, "tile_rects");
            if (!rectsPath.empty() && assetExists(rectsPath)) {
                content.tileRectsPath = rectsPath;
                auto rects = loadTileRects(rectsPath, content.tilesetId);
                if (!rects) {
                    return tl::unexpected(LoadError{
                        LoadError::Code::InvalidData, rectsPath, {},
                        rects.error().message});
                }
                content.tileRects = std::move(*rects);
            }
            const std::string fp =
                resolveAsset(content.manifest, "building_frames");
            if (!fp.empty() && assetExists(fp)) {
                auto frames = loadBuildingFrames(fp, content.tilesetId);
                if (!frames) {
                    return tl::unexpected(LoadError{
                        LoadError::Code::InvalidData, fp, {},
                        frames.error().message});
                }
                content.buildingFrames = std::move(*frames);
            }
        }
    }

    // Старые сейвы не содержат meta.mapPath: для JSON-уровня путь
    // восстанавливаем по campaign/number, иначе «Начать с начала» после
    // загрузки внутри сессии откроет прежнюю карту.
    if (!mapPathFromSave && content.levelFile.fromJson &&
        content.levelFile.number > 0) {
        const std::string fallbackPath = levelPath(
            content.manifest, content.levelFile.campaign,
            content.levelFile.number);
        if (!fallbackPath.empty()) {
            content.mapPath = fallbackPath;
            content.levelFile.path = fallbackPath;
        }
    }

    const json::Value* mapJson = field(*payload, "map");
    if (!mapJson) return bad(path + ": нет карты");
    const int w = getInt(*mapJson, "width", 0);
    const int h = getInt(*mapJson, "height", 0);
    if (w < 8 || h < 8 || w > 256 || h > 256) return bad(path + ": плохой размер карты");
    const json::Value* tiles = field(*mapJson, "tiles");
    if (!tiles || int(tiles->items().size()) != w * h)
        return bad(path + ": тайлы не совпадают с размером");
    content.map.width = std::uint16_t(w);
    content.map.height = std::uint16_t(h);
    content.map.tiles.resize(std::size_t(w) * std::size_t(h));
    for (int i = 0; i < w * h; ++i)
        content.map.tiles[std::size_t(i)] =
            std::uint16_t(tiles->items()[std::size_t(i)].asInt(0));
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
    state.aiLevTyp = getInt(
        *payload, "aiLevTyp",
        content.limits.valid ? content.limits.levTyp : 0);
    state.waveActivated = getBool(*payload, "waveActivated", false);
    state.waveActivationOffset =
        getInt(*payload, "waveActivationOffset", 0);
    state.timedAssault = getBool(*payload, "timedAssault", false);
    state.bossPatched = getBool(*payload, "bossPatched", false);
    state.caveHeroSeen = getBool(*payload, "caveHeroSeen", false);
    // P5: читаем новые ключи ai0*/ai1*; если их нет — старые плоские
    // ключи достаются активной AI-стороне (совместимость сейвов).
    {
        const int aiSide = state.aiSide();
        auto aiInt = [&](int s, const char* suffix, const char* oldKey,
                         int fallback) -> int {
            const std::string key = "ai" + std::to_string(s) + suffix;
            if (field(*payload, key.c_str()))
                return getInt(*payload, key.c_str(), fallback);
            if (s == aiSide) return getInt(*payload, oldKey, fallback);
            return fallback;
        };
        auto aiBool = [&](int s, const char* suffix, const char* oldKey,
                          bool fallback) -> bool {
            const std::string key = "ai" + std::to_string(s) + suffix;
            if (field(*payload, key.c_str()))
                return getBool(*payload, key.c_str(), fallback);
            if (s == aiSide) return getBool(*payload, oldKey, fallback);
            return fallback;
        };
        for (int s = 0; s < 2; ++s) {
            AiState& a = state.ai[s];
            a.upgradeCounter =
                aiInt(s, "UpgradeCounter", "aiUpgradeCounter", 0);
            a.waveTimer = aiInt(s, "WaveTimer", "aiWaveTimer", 0);
            a.waveSize = aiInt(s, "WaveSize", "aiWaveSize", 0);
            a.alert = aiInt(s, "Alert", "aiAlert", 0);
            a.rallyX = aiInt(s, "RallyX", "aiRallyX", -1);
            a.rallyY = aiInt(s, "RallyY", "aiRallyY", -1);
            a.waveRemaining =
                aiInt(s, "WaveRemaining", "aiWaveRemaining", 0);
            a.waveUnitType =
                aiInt(s, "WaveUnitType", "aiWaveUnitType", -1);
            a.waveAwaitingPromotion = aiBool(
                s, "WaveAwaitingPromotion", "aiWaveAwaitingPromotion",
                false);
            a.targetUnitId = aiInt(s, "TargetUnit", "aiTargetUnit", -1);
            a.targetBuildingId =
                aiInt(s, "TargetBuilding", "aiTargetBuilding", -1);
            a.harvestPercent =
                aiInt(s, "HarvestPercent", "aiHarvestPercent", 100);
            a.aggressionPercent =
                aiInt(s, "AggressionPercent", "aiAggressionPercent", 100);
            a.starvedTicks =
                aiInt(s, "StarvedTicks", "aiStarvedTicks", 0);
            a.lastPurchaseTick =
                aiInt(s, "LastPurchaseTick", "aiLastPurchaseTick", -1);
            a.lastPurchaseType =
                aiInt(s, "LastPurchaseType", "aiLastPurchaseType", -1);
        }
    }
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
    // Если сейв несёт определения зон и триггеров — восстанавливаем их
    // (см. saveGame). Старые сейвы хранят только fired-флаги; для них ниже
    // остаётся прежний путь: флаги применяются к триггерам текущей карты.
    auto strField = [](const json::Value& o, const char* key) {
        const json::Value* v = field(o, key);
        return v ? v->asString() : std::string();
    };
    if (const json::Value* mission = field(*payload, "mission");
        mission && mission->isObject()) {
        content.mission.id = strField(*mission, "id");
        content.mission.name = strField(*mission, "name");
        content.mission.human =
            getInt(*mission, "human", content.mission.human);
        content.mission.briefing = strField(*mission, "briefing");
        content.mission.briefingLines.clear();
        if (const json::Value* lines = field(*mission, "briefingLines"))
            for (const json::Value& line : lines->items())
                content.mission.briefingLines.push_back(line.asString());
    }
    if (const json::Value* zones = field(*payload, "zones");
        zones && zones->isArray()) {
        state.zones.clear();
        for (const json::Value& o : zones->items()) {
            Zone z;
            z.id = getInt(o, "id");
            z.name = strField(o, "name");
            z.x = getInt(o, "x");
            z.y = getInt(o, "y");
            z.w = getInt(o, "w", 1);
            z.h = getInt(o, "h", 1);
            z.side = getInt(o, "side", -1);
            state.zones.push_back(z);
        }
    }
    // Пустой массив — тоже определение состояния: в сейве кампании
    // триггеров нет, и они не должны достаться от ранее загруженной карты.
    // Непустой массив bool — старый формат флагов, его обрабатываем ниже.
    if (const json::Value* trig = field(*payload, "triggers");
        trig && trig->isArray() &&
        (trig->items().empty() || trig->items()[0].isObject())) {
        state.triggers.clear();
        for (const json::Value& o : trig->items()) {
            Trigger t;
            t.id = getInt(o, "id");
            t.name = strField(o, "name");
            t.when = TriggerWhen(std::uint8_t(getInt(o, "when", 0)));
            t.zone = getInt(o, "zone", -1);
            t.side = getInt(o, "side", -1);
            t.count = getInt(o, "count", 1);
            t.ticks = getInt(o, "ticks");
            t.then = TriggerThen(std::uint8_t(getInt(o, "then", 0)));
            t.text = strField(o, "text");
            t.fired = getBool(o, "fired", false);
            state.triggers.push_back(t);
        }
    }
    state.researchTicks.assign(14, 0);

    if (const json::Value* units = field(*payload, "units")) {
        for (const json::Value& o : units->items()) {
            UnitState u;
            u.id = getInt(o, "id");
            u.type = getInt(o, "type");
            u.owner = getInt(o, "owner");
            u.x = getInt(o, "x");
            u.y = getInt(o, "y");
            if (u.x < 0 || u.y < 0 || u.x >= w * kCellUnits ||
                u.y >= h * kCellUnits)
                return bad(path + ": координаты юнита вне карты");
            u.direction = getInt(o, "dir");
            u.hp = getInt(o, "hp");
            u.defense = getInt(o, "def");
            u.mana = getInt(o, "mana");
            u.action = UnitAction(getInt(o, "action", 0));
            u.stance = UnitStance(getInt(o, "stance", 0));
            u.revertMoveOnlyOnArrive =
                getBool(o, "revert_move_only", false);
            u.groupMove = getBool(o, "groupMove", false);
            u.squadId = getInt(o, "squadId", -1);
            u.groupOrderWait = getInt(o, "groupOrderWait", 0);
            u.groupOrderWaitX = getInt(o, "groupOrderWaitX", -1);
            u.groupOrderWaitY = getInt(o, "groupOrderWaitY", -1);
            u.groupOrderWaiting = getBool(o, "groupOrderWaiting", false);
            u.siegeForced = getBool(o, "siegeForced", false);
            u.queuedMove = getBool(o, "queuedMove", false);
            u.timer = getInt(o, "timer");
            u.aiHoldTicks = getInt(o, "aiHoldTicks", 0);
            u.makeWayTicks = getInt(o, "makeWayTicks", 0);
            u.standTicks = getInt(o, "standTicks", 0);
            u.autoSupport = getBool(o, "autoSupport", false);
            u.targetId = getInt(o, "target", -1);
            u.groupTargetId = getInt(o, "groupTarget", -1);
            u.groupSlotX = getInt(o, "groupSlotX", -1);
            u.groupSlotY = getInt(o, "groupSlotY", -1);
            u.groupBlockedTicks = getInt(o, "groupBlockedTicks", 0);
            u.targetBuildingId = getInt(o, "targetBuilding", -1);
            u.autoTarget = getBool(o, "autoTarget", false);
            u.autoIgnoreTargetId =
                getInt(o, "autoIgnoreTarget", -1);
            u.autoIgnoreTicks = getInt(o, "autoIgnoreTicks", 0);
            u.autoBlockedRetries =
                getInt(o, "autoBlockedRetries", 0);
            u.guardX = getInt(o, "guardX", -1);
            u.guardY = getInt(o, "guardY", -1);
            u.guardReturnTries =
                getInt(o, "guardReturnTries", 0);
            u.guardWaitTicks = getInt(o, "guardWaitTicks", 0);
            u.attackCellX = getInt(o, "attackCellX", -1);
            u.attackCellY = getInt(o, "attackCellY", -1);
            u.attackPhase = getInt(o, "phase");
            u.attackTicksLeft = getInt(o, "phaseTicks");
            u.retaliateId = getInt(o, "retaliate", -1);
            u.raiseTargetId = getInt(o, "raise", -1);
            u.pendingSpellId = getInt(o, "pendingSpell", -1);
            u.pendingSpellTargetId =
                getInt(o, "pendingSpellTarget", -1);
            u.pendingSpellX = getInt(o, "pendingSpellX", -1);
            u.pendingSpellY = getInt(o, "pendingSpellY", -1);
            if (u.pendingSpellId >= 0 &&
                (u.pendingSpellId < 10 || u.pendingSpellId > 21 ||
                 u.pendingSpellX < 0 || u.pendingSpellY < 0 ||
                 u.pendingSpellX >= w || u.pendingSpellY >= h))
                cancelPendingSpell(u);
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
            if (const json::Value* wps = field(o, "waypoints"))
                for (const json::Value& pair : wps->items())
                    if (pair.isArray() && pair.items().size() >= 2) {
                        // Старые сейвы: [x,y] = Move; новые:
                        // [x,y,kind,buildingId].
                        const int kind = pair.items().size() >= 3
                                             ? pair.items()[2].asInt()
                                             : int(QueuedOrder::Move);
                        const int buildingId = pair.items().size() >= 4
                                                   ? pair.items()[3].asInt()
                                                   : -1;
                        u.waypoints.emplace_back(
                            pair.items()[0].asInt(), pair.items()[1].asInt(),
                            std::uint8_t(kind), buildingId);
                    }
            u.stuckTicks = getInt(o, "stuck");
            u.harvestPhase = getInt(o, "harvestPhase");
            u.harvestX = getInt(o, "harvestX", -1);
            u.harvestY = getInt(o, "harvestY", -1);
            u.harvestOriginX = getInt(o, "harvestOriginX", u.harvestX);
            u.harvestOriginY = getInt(o, "harvestOriginY", u.harvestY);
            u.mineEnterX = getInt(o, "mineEnterX", -1);
            u.mineEnterY = getInt(o, "mineEnterY", -1);
            u.harvestMine = getBool(o, "harvestMine");
            u.harvestManual = getBool(o, "harvestManual", false);
            u.hitRecentlyTicks = getInt(o, "hitRecentlyTicks", 0);
            u.cargoMineX = getInt(o, "cargoMineX", -1);
            u.cargoMineY = getInt(o, "cargoMineY", -1);
            u.harvestTimer = getInt(o, "harvestTimer");
            u.carryKind = getInt(o, "carryKind", -1);
            u.carryAmount = getInt(o, "carryAmount");
            u.baseType = getInt(o, "baseType", -1);
            u.inside = getBool(o, "inside");
            u.buildType = getInt(o, "buildType", -1);
    u.buildSiteX = getInt(o, "buildSiteX", -1);
    u.buildSiteY = getInt(o, "buildSiteY", -1);
            u.buildTicksLeft = getInt(o, "buildTicks");
            u.buildId = getInt(o, "buildId", -1);
            // Старые сейвы не содержат поле: стоимость тогда списывалась
            // в orderBuild, поэтому для них приказ считается уже оплаченным.
            u.buildCostPending = getBool(o, "buildCostPending", false);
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
    // summoned — единственный источник истины о временности призыва: он
    // сохраняется и читается для каждого юнита. Тип 19 сам по себе больше не
    // делает юнита призывом (это ломало бы стартовых/редакторских скелетов
    // без TTL). Старые сейвы без поля summoned читаются как обычные юниты;
    // совместимость со старыми сейвами не поддерживается (решение 2026-12-30).
    if (state.nextUnitId < 0 || state.nextUnitId > kMaxSaveEntityId)
        return bad(path + ": nextUnit вне допустимого диапазона");
    {
        std::vector<char> seen(static_cast<std::size_t>(state.nextUnitId), 0);
        for (const UnitState& u : state.units) {
            if (u.id < 0 || u.id >= state.nextUnitId)
                return bad(path + ": id юнита вне диапазона nextUnit");
            if (seen[std::size_t(u.id)])
                return bad(path + ": повторяется id юнита");
            seen[std::size_t(u.id)] = 1;
        }
    }
    if (state.nextBuildingId < 0 || state.nextBuildingId > kMaxSaveEntityId)
        return bad(path + ": nextBuilding вне допустимого диапазона");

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
            b.canceled = getBool(o, "canceled", false);
            b.rallyX = getInt(o, "rallyX", -1);
            b.rallyY = getInt(o, "rallyY", -1);
            if (const json::Value* rw = field(o, "rallyWaypoints"))
                for (const json::Value& pair : rw->items())
                    if (pair.isArray() && pair.items().size() >= 2)
                        b.rallyWaypoints.emplace_back(
                            pair.items()[0].asInt(),
                            pair.items()[1].asInt());
            state.buildings.push_back(b);
        }
    }
    {
        std::vector<char> seen(static_cast<std::size_t>(state.nextBuildingId), 0);
        for (const BuildingState& b : state.buildings) {
            if (b.id < 0 || b.id >= state.nextBuildingId)
                return bad(path + ": id здания вне диапазона nextBuilding");
            if (seen[std::size_t(b.id)])
                return bad(path + ": повторяется id здания");
            seen[std::size_t(b.id)] = 1;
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
            b.canceled = getBool(o, "canceled", false);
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

    // В сейве лежат абсолютные остатки, а ResourcePool начинает каждую
    // сторону со значений start из resources.json. Стартовые значения
    // снимаем: иначе каждая загрузка прибавляла бы их заново
    // (лес 150 -> 300 -> 450 ...), а не восстанавливала сохранённое.
    state.pools.clear();
    for (int i = 0; i < 2; ++i) {
        state.pools.emplace_back(content.resources, 2);
        ResourcePool& pool = state.pools.back();
        for (int k = 0; k < pool.kindCount(); ++k) {
            const int start = content.resources.kinds[std::size_t(k)].start;
            if (start != 0) pool.add(i, k, -start);
        }
    }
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
        // Старый формат — массив bool с одними флагами срабатывания.
        // Если в сейве лежат объекты, определения уже восстановлены выше,
        // и перезаписывать их здесь нельзя: asBool() вернул бы false.
        const bool defined =
            !tr->items().empty() && tr->items()[0].isObject();
        if (!defined) {
            for (std::size_t i = 0;
                 i < tr->items().size() && i < state.triggers.size(); ++i)
                state.triggers[i].fired = tr->items()[i].asBool(false);
        }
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
            f.px = getInt(o, "px", -1);
            f.py = getInt(o, "py", -1);
            f.pvx = getInt(o, "pvx", 0);
            f.pvy = getInt(o, "pvy", 0);
            f.phase = getInt(o, "phase", 0);
            // Старый сейв без пиксельных координат: смерч продолжает
            // жизнь из центра клетки, без дрейфа (vx/vy — старые поля).
            if (f.px < 0 || f.py < 0) {
                f.px = f.x * kCellUnits + kCellUnits / 2;
                f.py = f.y * kCellUnits + kCellUnits / 2;
                f.pvx = 0;
                f.pvy = 0;
                f.phase = 0;
            }
            state.spellFields.push_back(f);
        }
    }
    if (const json::Value* wh = field(*payload, "wallHits")) {
        for (const json::Value& item : wh->items())
            state.wallHits.emplace_back(getInt(item, "cell"),
                                        getInt(item, "hits"));
    }
    if (const json::Value* bh = field(*payload, "buildHelperFrac")) {
        for (const json::Value& item : bh->items())
            state.buildHelperFrac.emplace_back(getInt(item, "id"),
                                               getInt(item, "frac"));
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

    // Туман и группы готовим локально: коммит только вместе с state/content.
    FogState stagedFog;
    bool hasStagedFog = false;
    std::vector<int> stagedGroups[10];

    if (fog) {
        if (!initFog(stagedFog, int(content.map.width),
                     int(content.map.height))) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "fog",
                "размер карты вне 0.." + std::to_string(kMaxMapDim)});
        }
        updateFog(stagedFog, state, content, state.playerSide);
        if (const json::Value* fogObj = field(*payload, "fog");
            fogObj && fogObj->isObject()) {
            const int sw = getInt(*fogObj, "subWidth", 0);
            const int sh = getInt(*fogObj, "subHeight", 0);
            const json::Value* seenVal = field(*fogObj, "seen");
            if (sw == stagedFog.subWidth && sh == stagedFog.subHeight &&
                seenVal) {
                const std::string mask = seenVal->asString();
                for (std::size_t i = 0;
                     i < mask.size() && i < stagedFog.seen.size(); ++i) {
                    if (mask[i] == '1') stagedFog.seen[i] = 1;
                }
            }
        }
        hasStagedFog = true;
    }

    // Контрольные группы: только живые существующие юниты.
    if (groups) {
        if (const json::Value* groupsArr = field(*payload, "groups");
            groupsArr && groupsArr->isArray()) {
            const auto& slots = groupsArr->items();
            for (int g = 0; g < 10 && std::size_t(g) < slots.size(); ++g) {
                if (!slots[std::size_t(g)].isArray()) continue;
                for (const json::Value& item :
                     slots[std::size_t(g)].items()) {
                    if (int(stagedGroups[g].size()) >= kMaxSquadSize) break;
                    const int id = item.asInt(-1);
                    const UnitState* u = state.findUnit(id);
                    if (u && u->alive) stagedGroups[g].push_back(id);
                }
            }
        }
    }
    outState = std::move(state);
    outContent = std::move(content);
    if (hasStagedFog) *fog = std::move(stagedFog);
    if (groups) {
        for (int g = 0; g < 10; ++g) groups[g] = std::move(stagedGroups[g]);
    }
    return {};
}

namespace {

constexpr const char* kQuickMetaPath = "saves/quicksave_meta.json";

std::string quickSavePath(int slotIdx) {
    return "saves/quicksave_" + std::to_string((slotIdx & 1) + 1) + ".json";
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
    const std::string text =
        "{\n  \"last_slot\": " + std::to_string(slotIdx & 1) + "\n}\n";
    (void)writeFileAtomicallyUtf8(kQuickMetaPath, text);
}

void fillSlotSummary(SaveSlotInfo& info, const std::string& prefix) {
    info.exists = fileExistsUtf8(info.path);
    if (!info.exists) {
        info.title = prefix + ": [пусто]";
        return;
    }
    json::Value root;
    std::string err;
    if (!json::parseFile(info.path, root, err)) {
        info.broken = true;
        info.error = "не разобрать JSON: " + err;
        info.title = prefix + ": повреждён";
        return;
    }
    auto env = validateSaveEnvelope(root, info.path);
    if (!env) {
        info.broken = true;
        info.error = formatError(env.error());
        info.title = prefix + ": повреждён";
        return;
    }
    const json::Value* pl = field(root, "payload");
    info.tick = getInt(*pl, "tick", 0);
    if (const json::Value* lv = field(*pl, "level")) {
        if (const json::Value* nm = field(*lv, "name"))
            info.levelName = nm->asString();
        if (const json::Value* cp = field(*lv, "campaign"))
            info.campaign = cp->asString();
        info.levelNumber = getInt(*lv, "number", 0);
    }
    if (const json::Value* meta = field(*pl, "meta")) {
        info.playerSide = getInt(*meta, "playerSide", -1);
        info.savedAt = static_cast<std::int64_t>(getNum(*meta, "savedAt", 0.0));
        if (const json::Value* sc = field(*meta, "screenshot"))
            info.screenshot = sc->asString();
        if (const json::Value* nm = field(*meta, "levelName");
            nm && !nm->asString().empty())
            info.levelName = nm->asString();
    }
    if (info.playerSide < 0) info.playerSide = getInt(*pl, "playerSide", -1);

    // Подпись: «Слот 3: Люди, миссия 3 — 11.12 05:20 (тик 1234)».
    std::string title = prefix + ": ";
    if (!info.campaign.empty()) title += (info.campaign == "kung") ? "Кунги"
                                                                  : "Люди";
    if (info.levelNumber > 0)
        title += ", миссия " + std::to_string(info.levelNumber);
    else if (!info.levelName.empty())
        title += info.levelName;
    if (info.savedAt > 0) {
        std::time_t t = static_cast<std::time_t>(info.savedAt);
        std::tm tm{};
#if defined(_WIN32)
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        char buf[32];
        std::strftime(buf, sizeof buf, "%d.%m %H:%M", &tm);
        title += " — ";
        title += buf;
    }
    title += " (тик " + std::to_string(info.tick) + ")";
    info.title = title;
}

}  // namespace

std::string mainSavePath(int index) {
    const int clamped =
        (index < 0) ? 0 : (index >= kMainSaveSlots ? kMainSaveSlots - 1 : index);
    return "saves/save_slot" + std::to_string(clamped + 1) + ".json";
}

tl::expected<std::string, LoadError> quickSaveRotate(
    const SimState& state, const Content& content, const FogState* fog,
    const std::vector<int>* groups) {
    const int last = readLastQuickSlot();
    const int next = (last < 0) ? 0 : ((last + 1) % kQuickSaveSlots);
    const std::string target = quickSavePath(next);
    auto saved = saveGame(state, content, target, fog, groups);
    if (!saved) return tl::unexpected(saved.error());
    writeLastQuickSlot(next);
    return target;
}

tl::expected<std::string, LoadError> quickLoadLatest(SimState& state,
                                                     Content& content,
                                                     FogState* fog,
                                                     std::vector<int>* groups) {
    const int last = readLastQuickSlot();
    if (last >= 0 && fileExistsUtf8(quickSavePath(last))) {
        const std::string target = quickSavePath(last);
        auto loaded = loadGame(state, content, target, fog, groups);
        if (!loaded) return tl::unexpected(loaded.error());
        return target;
    }
    for (int i = 0; i < kQuickSaveSlots; ++i) {
        const std::string p = quickSavePath(i);
        if (fileExistsUtf8(p)) {
            auto loaded = loadGame(state, content, p, fog, groups);
            if (!loaded) return tl::unexpected(loaded.error());
            return p;
        }
    }
    return tl::unexpected(LoadError{LoadError::Code::NotFound, {},
                                    {}, "нет быстрых сохранений"});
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

SaveSlotInfo latestSaveSlotFrom(const std::vector<SaveSlotInfo>& slots) {
    SaveSlotInfo best;
    bool have = false;
    for (const SaveSlotInfo& s : slots) {
        if (!s.exists || s.broken) continue;
        if (!have || s.savedAt > best.savedAt ||
            (s.savedAt == best.savedAt && s.tick > best.tick) ||
            (s.savedAt == best.savedAt && s.tick == best.tick &&
             s.path > best.path)) {
            best = s;
            have = true;
        }
    }
    if (!have) best = SaveSlotInfo{};
    return best;
}

SaveSlotInfo latestSaveSlot() {
    return latestSaveSlotFrom(listSaveSlots());
}

bool deleteSaveSlot(const std::string& path, const std::string& screenshot) {
    if (path.empty()) return false;
    bool known = false;
    for (int i = 0; i < kMainSaveSlots; ++i)
        if (path == mainSavePath(i)) known = true;
    for (int i = 0; i < kQuickSaveSlots; ++i)
        if (path == quickSavePath(i)) known = true;
    if (!known) return false;
    if (std::remove(path.c_str()) != 0) return false;
    // Скриншот не критичен: файл сейва уже удалён.
    // Путь пришёл из файла сейва, поэтому проверяем его так же, как пути
    // модов: только относительный путь без «..» и диска.
    if (!screenshot.empty() && isSafeRelativePath(screenshot) &&
        (screenshot.rfind("saves/", 0) == 0 ||
         screenshot.rfind("screenshots/", 0) == 0))
        (void)std::remove(screenshot.c_str());
    return true;
}

}  // namespace data
}  // namespace br
