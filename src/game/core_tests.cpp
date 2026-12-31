// game/core_tests — точка входа аудита ядра и тесты миссий, сейвов и UI.
#include "game/core_tests.h"
#include "game/core_tests_internal.h"
#include "game/test_temp.h"

#include <clocale>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/content_validate.h"
#include "core/building_menu.h"
#include "core/file_io.h"
#include "core/fog.h"
#include "core/group.h"
#include "core/json.h"
#include "core/level.h"
#include "core/level_file.h"
#include "core/mission.h"
#include "core/resources.h"
#include "core/rules.h"
#include "core/sim.h"
#include "core/sim_internal.h"
#include "core/terrain.h"
#include "core/tile_rects.h"
#include "data/game_content.h"
#include "data/level_json.h"
#include "data/savegame.h"
#include "render/font.h"
#include "game/state.h"
#include "game/keys.h"
#include "game/build_info.h"
#include "core/sim_ai.h"
#include "render/world_view.h"
#include "ui/debug_menu.h"
#include "core/unit_menu.h"
#include "ui/hud.h"
#include "ui/ui_config.h"

namespace br {

void runCoreMissionTests(Content& content, std::uint32_t simSeed,
                         CoreTestRunner& runner) {
    // Безопасность путей, точность JSON и семантика данных.
    {
        runner.check(
            "file_io: безопасный относительный путь",
            isSafeRelativePath("a/b.dat") &&
                isSafeRelativePath("a\\b.dat") &&
                !isSafeRelativePath("") && !isSafeRelativePath("/abs") &&
                !isSafeRelativePath("..") &&
                !isSafeRelativePath("a/../b") && !isSafeRelativePath("C:/x"));
        runner.check(
            "file_io: traversal и абсолютные пути отклоняются",
            resolveRelativePath("assets/data/x.json", "../../../etc/passwd")
                    .empty() &&
                resolveRelativePath("assets/data/x.json", "C:/x").empty() &&
                resolveRelativePath("assets/data/x.json", "/etc/passwd")
                    .empty());
    }
    {
        FogState fog;
        const bool badNeg = !initFog(fog, -3, -5) && fog.width == 0 &&
                            fog.visible.empty();
        const bool badBig = !initFog(fog, kMaxMapDim + 1, 2000) &&
                            fog.width == 0 && fog.subWidth == 0 &&
                            fog.visible.empty() && fog.seen.empty();
        const bool okFixed =
            initFog(fog, 256, 256) &&
            fog.visible.size() == 256u * 256u * 4u && fog.seen.size() ==
                                                        fog.visible.size();
        runner.check(
            "fog: initFog валидирует размеры и сбрасывает слой при отказе",
            badNeg && badBig && okFixed);
    }
    {
        json::Value parsed;
        std::string jerr;
        const bool ok =
            json::parse("0.1", parsed, jerr) &&
            json::parse(json::dump(parsed), parsed, jerr);
        runner.check("json: dump/parse сохраняет нецелое без потерь",
                     ok && parsed.asNumber(-1.0) == 0.1);
    }
    {
        json::Value frac;
        json::Value whole;
        json::Value neg;
        std::string jerr;
        int out = -1;
        const bool parsed = json::parse("1.5", frac, jerr) &&
                            json::parse("1", whole, jerr) &&
                            json::parse("-1", neg, jerr);
        const bool bad =
            parsed && !json::intInRange(frac, 0, 2, out);
        const bool good =
            parsed && json::intInRange(whole, 0, 2, out) && out == 1;
        const bool low =
            parsed && !json::intInRange(neg, 0, 2, out);
        runner.check("json: intInRange отвергает нецелые и выход за границы",
                     bad && good && low);
    }
    {
        json::Value v;
        std::string jerr;
        const std::string bom = "\xEF\xBB\xBF{\"a\":1}";
        runner.check("json: BOM в начале файла пропускается",
                     json::parse(bom, v, jerr) && v.find("a") != nullptr);
    }
    {
        json::Value v;
        std::string jerr;
        const std::string bad = "\xEF\xBB\xBF{";
        const bool failed = !json::parse(bad, v, jerr);
        runner.check("json: позиция ошибки учитывает BOM",
                     failed && jerr.find("позиции 4") != std::string::npos);
    }
    {
        json::Value v;
        std::string jerr;
        const bool cyr =
            json::parse("\"\\u0410\"", v, jerr) && v.asString() == "\xD0\x90";
        const bool emoji = json::parse("\"\\uD83D\\uDE00\"", v, jerr) &&
                           v.asString() == "\xF0\x9F\x98\x80";
        const bool badHex = !json::parse("\"\\uZZZZ\"", v, jerr) &&
                            jerr.find("hex-цифра") != std::string::npos;
        runner.check("json: \\uXXXX — кириллица, суррогаты и ошибка",
                     cyr && emoji && badHex);
    }
    {
        const char* prev = std::setlocale(LC_NUMERIC, nullptr);
        const std::string prevCopy = prev ? prev : "C";
        std::setlocale(LC_NUMERIC, "ru_RU.UTF-8");
        json::Value v;
        std::string jerr;
        const bool ok = json::parse("1.5", v, jerr) && v.asNumber() == 1.5;
        std::setlocale(LC_NUMERIC, prevCopy.c_str());
        runner.check("json: разбор числа не зависит от LC_NUMERIC", ok);
    }
    {
        Content bad = content;
        UnitSprite s;
        s.id = -1;
        s.width = 16;
        s.height = 16;
        s.frames = 1;
        bad.catalog.units.push_back(s);
        std::string verr;
        const bool strictOk = validateContent(bad, true, &verr);
        const bool softOk = validateContent(bad, false, &verr);
        runner.check("контент: отрицательный unit id фатален и без strict",
                     !strictOk && !softOk && !verr.empty());
    }
    {
        auto lfR = loadLevelFile("assets/levels/level_human_01.json");
        runner.check("level_file: loadLevelFile читает метаданные",
                     lfR && lfR->valid && lfR->number == 1 &&
                         lfR->campaign == "human" &&
                         lfR->master == Side::Human &&
                         lfR->biome == Biome::Winter);
        auto lf05 = loadLevelFile("assets/levels/level_human_05.json");
        runner.check("level_file: start.known_spells миссии 5",
                     lf05 && lf05->knownCleric == 1 &&
                         lf05->knownWizard == 0);
    }
    {
        auto directR = loadLevelFile("assets/levels/level_human_01.json");
        LevelFile direct;
        if (directR) direct = std::move(*directR);
        MapData scratch;
        auto viaR = data::loadLevelJson(
            "assets/levels/level_human_01.json");
        LevelFile viaJson;
        if (viaR) viaJson = std::move(viaR->meta);
        runner.check(
            "level_file: метаданные совпадают с loadLevelJson",
            directR && viaR && direct.number == viaJson.number &&
                direct.campaign == viaJson.campaign &&
                direct.master == viaJson.master &&
                direct.biome == viaJson.biome &&
                direct.mapType == viaJson.mapType &&
                direct.music == viaJson.music &&
                direct.startMoney == viaJson.startMoney &&
                direct.startWood == viaJson.startWood &&
                direct.end == viaJson.end &&
                direct.sourceMap == viaJson.sourceMap &&
                direct.taskLines == viaJson.taskLines);
    }
    {
        json::Value root;
        std::string jerr;
        const bool parsed = json::parse(
            R"({"schema":"black-raven.level/1","campaign":"human","level":1,
                "files":{"map":"x.MAP"},
                "params":{"MASTER":2},"start":{},"logic":{}})",
            root, jerr);
        bool ok = false;
        if (parsed) {
            auto lr = loadLevelFileFromJson(root, "test");
            ok = !lr && lr.error().message.find("MASTER") !=
                            std::string::npos;
        }
        runner.check("level_file: MASTER вне 0..1 — ошибка", ok);
    }
    {
        json::Value root;
        std::string jerr;
        const bool parsed = json::parse(
            R"({"schema":"black-raven.level/1","campaign":"human","level":1,
                "files":{"map":"x.MAP"},
                "params":"x","start":{},"logic":{}})",
            root, jerr);
        bool ok = false;
        if (parsed) {
            auto lr = loadLevelFileFromJson(root, "test");
            ok = !lr &&
                 lr.error().message.find("params") != std::string::npos;
        }
        runner.check("level_file: params не объект — ошибка", ok);
    }
    {
        // T8: битый roles.forest через мод — внятная ошибка, не падение.
        const std::string modsDir = testTempPath("ctest_roles_mod");
        const std::string rolesData = modsDir + "/roles_bad/data";
        std::error_code ec;
        std::filesystem::create_directories(rolesData, ec);
        {
            std::ofstream bad(rolesData + "/tiles_semantics.json",
                              std::ios::binary);
            bad << "{\"roles\":{\"forest\":[\"abc\"]}}";
        }
        std::string manifestText;
        {
            std::ifstream in("assets/manifest.json", std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            manifestText = ss.str();
        }
        const std::string from = "\"mods_dir\": \"mods\"";
        const std::string to = "\"mods_dir\": \"" + modsDir + "\"";
        const std::size_t pos = manifestText.find(from);
        if (pos != std::string::npos)
            manifestText.replace(pos, from.size(), to);
        const std::string modsFrom = "\"mods\": []";
        const std::string modsTo = "\"mods\": [\"roles_bad\"]";
        const std::size_t mpos = manifestText.find(modsFrom);
        if (mpos != std::string::npos)
            manifestText.replace(mpos, modsFrom.size(), modsTo);
        const std::string manifestPath =
            testTempPath("ctest_roles_manifest.json");
        {
            std::ofstream out(manifestPath, std::ios::binary);
            out << manifestText;
        }
        auto badR = loadContent(manifestPath, "");
        const std::string err =
            badR ? std::string() : badR.error().message;
        runner.check("контент: roles.forest: не-число — внятная ошибка",
                     err.find("roles.forest: ожидалось число") !=
                         std::string::npos);
    }
    {
        const bool exact =
            parseEndCondition("wave_activation") ==
            EndCondition::WaveActivation;
        const bool param = parseEndCondition("wave_activation_16") ==
                           EndCondition::WaveActivation;
        const bool glued = parseEndCondition("wave_activationXYZ") ==
                           EndCondition::Standard;
        const bool inside = parseEndCondition("my_wave_activation") ==
                            EndCondition::Standard;
        const bool empty = parseEndCondition("") == EndCondition::Standard;
        const bool cave =
            parseEndCondition("cave_exit") == EndCondition::CaveExit;
        runner.check("level: условие конца — точный префикс с «_»", exact &&
                        param && glued && inside && empty && cave);
    }
    {
        const bool comboWave =
            parseEndCondition("standard+wave_activation") ==
            EndCondition::WaveActivation;
        const bool comboTime =
            parseEndCondition("standard+timed_assault") ==
            EndCondition::TimedAssault;
        const bool comboBoss =
            parseEndCondition("standard+boss_patch") ==
            EndCondition::BossPatch;
        const bool antiOnly =
            parseEndCondition(
                "standard+anti_tamper_bomb+anti_tamper_crc") ==
            EndCondition::Standard;
        const bool antiWithWave =
            parseEndCondition(
                "standard+anti_tamper_crc+wave_activation") ==
            EndCondition::WaveActivation;
        const bool unknown =
            parseEndCondition("standard+unknown_trigger") ==
            EndCondition::Standard;
        const bool conflict =
            parseEndCondition("wave_activation+timed_assault") ==
            EndCondition::Standard;
        runner.check("level: составное условие и античит-маркеры",
                     comboWave && comboTime && comboBoss && antiOnly &&
                         antiWithWave && unknown && conflict);
    }
    {
        std::vector<LevelFile> levels;
        const std::string scanErr =
            data::scanLevels(content.manifest, levels);
        bool allOk = scanErr.empty() && levels.size() == 32;
        for (const LevelFile& lf : levels) {
            EndCondition expected = EndCondition::Standard;
            if (lf.campaign == "human") {
                if (lf.number == 1)
                    expected = EndCondition::BuildSevenHouses;
                else if (lf.number == 5 || lf.number == 10)
                    expected = EndCondition::CaveExit;
                else if (lf.number == 13)
                    expected = EndCondition::WaveActivation;
                else if (lf.number == 14)
                    expected = EndCondition::BossPatch;
            } else if (lf.campaign == "kung") {
                if (lf.number == 6 || lf.number == 12)
                    expected = EndCondition::CaveExit;
                else if (lf.number == 8)
                    expected = EndCondition::TimedAssault;
            }
            if (lf.end != expected || lf.endCondition.empty())
                allOk = false;
        }
        runner.check("миссии: все 32 JSON дают ожидаемое условие конца",
                     allOk);
    }
    {
        auto framesR = loadBuildingFrames("assets/data/building_frames.json",
                                          content.tilesetId);
        BuildingFrames frames;
        if (framesR) frames = std::move(*framesR);
        bool hasSize2 = false;
        bool tailEmpty = true;
        if (framesR) {
            for (const BuildingFrame& f : frames.byTile) {
                if (f.size != 2) continue;
                hasSize2 = true;
                for (int i = 4; i < 9; ++i)
                    if (f.tiles[std::size_t(i)] != -1) tailEmpty = false;
            }
        }
        runner.check("рамки зданий: size=2 оставляет хвост tiles пустым",
                     framesR && hasSize2 && tailEmpty);
    }
    {
        MapData bad;
        bad.width = 8;
        bad.height = 8;
        bad.tiles.assign(8 * 8, 1);
        RawSection zones;
        zones.id = 8;  // kSecZones
        const std::string broken = "{not json";
        zones.data.assign(broken.begin(), broken.end());
        bad.sections.push_back(zones);

        const std::string tmp = testTempPath("ctest_bad_zones.brmap");
        const std::string werr = saveMap(bad, tmp);
        auto loadedR = werr.empty() ? loadMap(tmp)
                                    : tl::expected<MapData, LoadError>(
                                          tl::unexpected(LoadError{
                                              LoadError::Code::InvalidData,
                                              tmp, {}, werr}));
        const bool loadFailed = !loadedR.has_value();
        const std::string lerr =
            loadFailed ? loadedR.error().message : std::string();
        runner.check("карта: битый JSON в ZONES даёт ошибку загрузки",
                     werr.empty() && loadFailed &&
                         lerr.find("ZONES") != std::string::npos);
    }
    {
        MapData badMap;
        badMap.width = 8;
        badMap.height = 8;
        badMap.tiles.assign(8 * 8, 1);
        UnitRecord badUnit;
        badUnit.owner = 0;
        badUnit.type = 0;
        badUnit.x = 250;
        badUnit.y = 250;
        badMap.units.push_back(badUnit);
        const std::string tmp = testTempPath("ctest_bad_units.brmap");
        const std::string werr = saveMap(badMap, tmp);
        auto loadedR = werr.empty() ? loadMap(tmp)
                                    : tl::expected<MapData, LoadError>(
                                          tl::unexpected(LoadError{
                                              LoadError::Code::InvalidData,
                                              tmp, {}, werr}));
        const std::string lerr =
            loadedR ? std::string() : loadedR.error().message;
        runner.check("карта: юнит вне карты даёт ошибку загрузки",
                     werr.empty() && !loadedR.has_value() &&
                         lerr.find("UNITS") != std::string::npos);
    }
    {
        runner.check("миссия: id не может быть путём",
                     !isSafeMissionId("../victim") &&
                         !isSafeMissionId("a/b") &&
                         !isSafeMissionId("..") &&
                         isSafeMissionId("w101_s4"));
    }
    {
        MapData many;
        many.width = 8;
        many.height = 8;
        many.tiles.assign(8 * 8, 1);
        RawSection empty;
        empty.id = 3;
        many.sections.assign(65534, empty);
        const std::string err = saveMap(
            many, testTempPath("ctest_too_many_sections.brmap"));
        runner.check("карта: >65533 секций отвергается при сохранении",
                     !err.empty());

        MapData manyUnits;
        manyUnits.width = 8;
        manyUnits.height = 8;
        manyUnits.tiles.assign(8 * 8, 1);
        manyUnits.units.assign(65536, UnitRecord{});
        const std::string uerr = saveMap(
            manyUnits, testTempPath("ctest_too_many_units.brmap"));
        runner.check("карта: >65535 юнитов отвергается при сохранении",
                     !uerr.empty());
    }
    {
        const std::string bigMap = testTempPath("ctest_too_big_map.brmap");
        {
            std::ofstream f(bigMap, std::ios::binary);
            const std::string chunk(4096, 'x');
            for (int i = 0; i < 1026; ++i)
                f.write(chunk.data(), std::streamsize(chunk.size()));
        }
        auto r = loadMap(bigMap);
        runner.check("карта: файл больше 4 МиБ отвергается",
                     !r.has_value());
    }
    {
        std::ifstream bin("assets/data/buildings.json", std::ios::binary);
        std::ostringstream ss;
        ss << bin.rdbuf();
        std::string text = ss.str();
        const std::string needle = "\"id\": 0";
        const std::size_t pos = text.find(needle);
        if (pos != std::string::npos)
            text.replace(pos, needle.size(), "\"id\": 2000000000");
        const std::string tmp =
            testTempPath("ctest_bad_building_id.json");
        {
            std::ofstream out(tmp, std::ios::binary);
            out << text;
        }
        auto rr = loadRulesFiles("assets/data/units.json", tmp);
        runner.check("правила: id здания вне 0..255 отвергается",
                     pos != std::string::npos && !rr.has_value());
    }
    {
        std::string big = "[";
        big.reserve(1000002);
        for (int i = 0; i < 500000; ++i) {
            if (i) big += ',';
            big += '0';
        }
        big += ']';
        json::Value parsed;
        std::string perr;
        const bool ok = json::parse(big, parsed, perr);
        runner.check("json: лимит числа узлов DOM",
                     !ok && perr.find("много") != std::string::npos);
    }

    // 5. Занятое здание: активны только кнопка текущего заказа и «Отмена».
    {
        SimState sim = initSim(content, simSeed);
        const int moneyIdx = content.resources.moneyIndex;
        const int curCash = sim.pools[0].amount(0, moneyIdx);
        if (curCash > 0) {
            const std::pair<int, int> s[1] = {{moneyIdx, curCash}};
            sim.pools[0].spend(0, s);
        }
        // Денег хватает на 1 ожидающий в очереди + 1 новый заказ.
        const int workerCost = content.rules.unit(0)
                                   ? content.rules.unit(0)->hireCost
                                   : 400;
        sim.pools[0].add(0, moneyIdx, workerCost * 2);
        int buildingId = -1;
        for (BuildingState& b : sim.buildings) {
            if (!b.alive || b.owner != content.mission.human || b.type < 0)
                continue;
            b.produceType = 0;   // здание что-то производит
            b.produceTicksLeft = 50;
            b.queue = {0};
            buildingId = b.id;
            break;
        }
        runner.check("панель: есть занятое здание", buildingId >= 0);
        if (buildingId >= 0) {
            // Дадим стороне запас еды, чтобы проверялся именно лимит золота.
            int hutType = -1;
            for (const BuildingInfo& bi : content.rules.buildings)
                if (bi.key == "hut") hutType = bi.id;
            if (hutType >= 0) {
                BuildingState hut;
                hut.type = hutType;
                hut.owner = content.mission.human;
                hut.alive = true;
                hut.hp = 100;
                hut.buildProgress = 0;
                sim.buildings.push_back(hut);
            }
            const std::vector<CmdButton> cmds =
                buildCommands(sim, content, {}, buildingId,
                              content.mission.human);
            runner.check("панель: ровно 6 слотов", cmds.size() == 6);
            runner.check("панель: 6-й слот — отмена",
                  cmds.size() == 6 && cmds.back().kind == CmdKind::Cancel);
            bool hireEnabledWithCount = false;
            bool othersDisabled = true;
            for (std::size_t i = 0; i + 1 < cmds.size(); ++i) {
                if (cmds[i].kind == CmdKind::Hire && cmds[i].arg == 0) {
                    hireEnabledWithCount =
                        cmds[i].enabled && cmds[i].queued == 2 &&
                        cmds[i].progress > 0.4f && cmds[i].progress < 0.6f;
                } else if (cmds[i].kind != CmdKind::None && cmds[i].enabled) {
                    othersDisabled = false;
                }
            }
            runner.check("панель: текущий заказ активен (queued=2, progress), прочие выключены",
                  hireEnabledWithCount && othersDisabled);

            // Списываем золото так, чтобы на ещё один дозаказ уже не хватало:
            // кнопка темнеет (enabled=false), но queued=2 и progress остаются.
            const std::pair<int, int> spendHalf[1] = {{moneyIdx, workerCost}};
            sim.pools[0].spend(0, spendHalf);
            const std::vector<CmdButton> cmdsLowGold =
                buildCommands(sim, content, {}, buildingId,
                              content.mission.human);
            bool disabledWithBadge = false;
            for (const CmdButton& cb : cmdsLowGold) {
                if (cb.kind == CmdKind::Hire && cb.arg == 0) {
                    disabledWithBadge =
                        !cb.enabled && cb.queued == 2 && cb.progress > 0.4f;
                }
            }
            runner.check("панель: при нехватке золота кнопка темнеет, но queued виден",
                  disabledWithBadge);
        }
    }

    // 7. maxB1/maxB2 скрывают кнопки стройки.
    {
        Content lim = content;
        lim.limits.valid = true;
        lim.limits.sides[0].maxB1 = 0;
        lim.limits.sides[0].maxB2 = 0;
        SimState sim = initSim(lim, simSeed);
        int worker = -1;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == 0 && u.type == 0) {
                worker = u.id;
                break;
            }
        runner.check("лимиты: рабочий найден", worker >= 0);
        if (worker >= 0) {
            UiContext pageCtx;
            pageCtx.cmdPage = 4;
            const auto p4 = buildCommands(sim, lim, {worker}, -1, 0,
                                          nullptr, pageCtx);
            bool build4 = false;
            for (const CmdButton& b : p4) {
                if (b.kind != CmdKind::Build) continue;
                const BuildingInfo* bi = content.rules.building(b.arg);
                if (bi && (bi->key == "hut" || bi->key == "shack"))
                    build4 = true;
            }
            runner.check("лимиты: maxB1=0 скрывает стройку", !build4);
            pageCtx.cmdPage = 5;
            const auto p5 = buildCommands(sim, lim, {worker}, -1, 0,
                                          nullptr, pageCtx);
            bool build5 = false;
            for (const CmdButton& b : p5)
                if (b.kind == CmdKind::Build) build5 = true;
            runner.check("лимиты: maxB2=0 скрывает стройку+", !build5);
        }
    }

    // 10. Меню кунгов и магов: свои постройки, без дублей заклинаний.
    {
        Content kContent = content;
        SimState sim = initSim(kContent, simSeed);
        sim.research[1].development = 2;
        sim.research[1].cleric = 3;
        sim.research[1].wizard = 3;
        sim.research[0].cleric = 3;
        sim.research[0].wizard = 3;
        kContent.limits.valid = true;
        kContent.limits.sides[0].maxCleric = 3;
        kContent.limits.sides[0].maxWizard = 3;
        kContent.limits.sides[1].maxCleric = 3;
        kContent.limits.sides[1].maxWizard = 3;
        kContent.limits.sides[1].maxB1 = 2;
        kContent.limits.sides[1].maxB2 = 4;

        UnitState workerK;
        workerK.id = sim.nextUnitId++;
        workerK.type = 9;
        workerK.owner = 1;
        workerK.alive = true;
        sim.units.push_back(workerK);

        UiContext menuCtx;
        menuCtx.cmdPage = 4;
        const std::vector<CmdButton> kBtns =
            buildCommands(sim, kContent, {workerK.id}, -1, 1, nullptr,
                          menuCtx);

        bool hasShack = false;
        bool hasHumanHut = false;
        for (const CmdButton& b : kBtns) {
            if (b.kind != CmdKind::Build) continue;
            if (b.arg == 18) hasShack = true;
            if (b.arg == 8) hasHumanHut = true;
        }
        runner.check("меню кунгов: рабочий строит Амбар (shack)", hasShack);
        runner.check("меню кунгов: рабочий не строит Избу людей", !hasHumanHut);

        for (int mageType : {5, 6, 14, 15}) {
            UnitState mage;
            mage.id = sim.nextUnitId++;
            mage.type = mageType;
            mage.owner = (mageType >= 14) ? 1 : 0;
            mage.mana = 240;
            mage.alive = true;
            sim.units.push_back(mage);

            const std::vector<CmdButton> mBtns =
                buildCommands(sim, kContent, {mage.id}, -1, mage.owner);
            int spellCount = 0;
            bool wrongSpell = false;
            for (const CmdButton& b : mBtns) {
                if (b.kind != CmdKind::Spell) continue;
                ++spellCount;
                if (mageType == 14 && (b.arg < 19 || b.arg > 21))
                    wrongSpell = true;
                if (mageType == 15 && (b.arg < 13 || b.arg > 15))
                    wrongSpell = true;
            }
            runner.check("меню мага " + std::to_string(mageType) +
                      ": ровно 6 кнопок",
                  mBtns.size() == 6 && spellCount == 3 && !wrongSpell);
        }
    }

    // 16. Руины разрушенного 3×3: оригинальная раскладка 17..25.
    {
        Content localContent = content;
        SimState sim = initSim(localContent, simSeed);
        BuildingState* razed = nullptr;
        for (BuildingState& b : sim.buildings)
            if (b.alive && b.size >= 3) {
                razed = &b;
                break;
            }
        runner.check("руины: найдено 3×3-здание", razed != nullptr);
        if (razed) {
            BuildingState copy = *razed;
            copy.alive = false;
            razed->alive = false;
            sim.razedBuildings.push_back(copy);
            br::applyDestroyedBuildings(sim, localContent);
            const int cx = copy.cx;
            const int cy = copy.cy;
            const auto tileAt = [&](int dx, int dy) {
                return localContent.map.tile(std::uint16_t(cx + dx),
                                             std::uint16_t(cy + dy));
            };
            runner.check("руины: центр 17", tileAt(0, 0) == 17);
            runner.check("руины: верхний левый 19", tileAt(-1, -1) == 19);
            runner.check("руины: верхний 20", tileAt(0, -1) == 20);
            runner.check("руины: левый 18", tileAt(-1, 0) == 18);
            runner.check("руины: правый нижний 23", tileAt(1, 1) == 23);
            runner.check("руины: клетка проходима", sim.grid.free(cx, cy));
        }
    }

    // 17. Миссия 113: порционная активация волн и победа.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::WaveActivation;
        sim.enemiesAtStart = 20;
        sim.units.clear();
        sim.buildings.clear();

        UnitState p;
        p.id = sim.nextUnitId++;
        p.type = 4;
        p.owner = 0;
        p.hp = 100;
        p.alive = true;
        sim.units.push_back(p);

        for (int i = 0; i < 20; ++i) {
            UnitState e;
            e.id = sim.nextUnitId++;
            e.type = 13;
            e.owner = 1;
            e.aiRole = AiRole::Guard;
            e.hp = 70;
            e.alive = true;
            sim.units.push_back(e);
        }

        sim.tick = 5;
        sim.ai[sim.aiSide()].waveTimer = 41;   // AI уменьшит до 40 (= 5 тиков pntACT)
        stepSim(sim, content);

        int activated = 0;
        for (const UnitState& u : sim.units)
            if (u.owner == 1 && u.aiRole == AiRole::WaveRecruit) ++activated;
        runner.check("миссия 113: активирована порция из 16 юнитов",
              activated == 16 && sim.waveActivationOffset == 16);

        for (UnitState& u : sim.units)
            if (u.owner == 1) {
                u.alive = false;
                u.hp = 0;
            }
        stepSim(sim, content);
        runner.check("миссия 113: победа после уничтожения врагов",
              sim.outcome == MissionOutcome::Win);
    }

    // 18. Миссия 208: поэтапный штурм (5 юнитов каждые 15 с с 03:00).
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::TimedAssault;
        sim.enemiesAtStart = 8;
        sim.units.clear();
        sim.buildings.clear();

        auto addUnit = [&](int owner, int type, int cx, int cy,
                           AiRole role) -> UnitState& {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.x = cx * kCellUnits + kCellUnits / 2;
            u.y = cy * kCellUnits + kCellUnits / 2;
            u.aiRole = role;
            const UnitStats* st = content.rules.unit(type);
            u.hp = st && st->health > 0 ? st->health : 50;
            u.alive = true;
            sim.units.push_back(u);
            return sim.units.back();
        };
        addUnit(0, 4, 2, 2, AiRole::Guard);
        // Рабочий стоит первым в списке, но приоритет у обычных бойцов.
        UnitState& worker = addUnit(1, 9, 30, 30, AiRole::Lumberjack);
        worker.harvestX = 10;
        worker.harvestY = 10;
        const int workerId = worker.id;
        addUnit(1, 13, 20, 20, AiRole::Guard);
        addUnit(1, 17, 21, 20, AiRole::Guard);
        addUnit(1, 5, 22, 20, AiRole::ClericGuard);
        addUnit(1, 7, 23, 20, AiRole::Guard);
        addUnit(1, 12, 24, 20, AiRole::Guard);
        addUnit(1, 12, 25, 20, AiRole::Guard);
        addUnit(1, 12, 26, 20, AiRole::Guard);

        const auto countAttackers = [&]() {
            int n = 0;
            for (const UnitState& u : sim.units) {
                if (!u.alive || u.owner == 0) continue;
                if (u.aiRole == AiRole::Attacker ||
                    u.aiRole == AiRole::ClericAttack ||
                    u.aiRole == AiRole::WizardAttack)
                    ++n;
            }
            return n;
        };

        sim.tick = SimState::kTimedAssaultStartTick - 1;
        stepSim(sim, content);
        runner.check("миссия 208: до 9000 тика штурм не начат",
              !sim.timedAssault);

        stepSim(sim, content);
        bool firstBatchOk = sim.timedAssault && countAttackers() == 5;
        for (const UnitState& u : sim.units) {
            if (u.owner != 1) continue;
            if (u.type == 13 || u.type == 17 || u.type == 12) {
                if (u.aiRole != AiRole::Attacker) firstBatchOk = false;
            } else if (u.type == 7 || u.type == 5 || u.type == 9) {
                if (u.aiRole == AiRole::Attacker ||
                    u.aiRole == AiRole::ClericAttack ||
                    u.aiRole == AiRole::WizardAttack)
                    firstBatchOk = false;
            }
        }
        if (const UnitState* workerNow = sim.findUnit(workerId)) {
            if (workerNow->harvestX < 0) firstBatchOk = false;
        } else {
            firstBatchOk = false;
        }
        runner.check("миссия 208: в 03:00 в атаку идут первые 5 обычных бойцов",
              firstBatchOk);

        sim.tick = SimState::kTimedAssaultStartTick +
                   SimState::kTimedAssaultIntervalTicks;
        stepSim(sim, content);
        bool secondBatchOk = countAttackers() == 8;
        bool allAttacking = true;
        bool harvestCanceled = true;
        for (const UnitState& u : sim.units) {
            if (!u.alive || u.owner != 1) continue;
            if (u.type == 5) {
                if (u.aiRole != AiRole::ClericAttack)
                    secondBatchOk = false;
            } else if (u.aiRole != AiRole::Attacker &&
                u.aiRole != AiRole::ClericAttack &&
                u.aiRole != AiRole::WizardAttack)
                allAttacking = false;
            if (u.harvestX >= 0) harvestCanceled = false;
        }
        runner.check("миссия 208: через 15 с выходят маг, катапульта и рабочий",
              secondBatchOk && allAttacking && harvestCanceled &&
                  sim.ai[1].alert == 0);

        for (UnitState& u : sim.units)
            if (u.owner == 1) {
                u.alive = false;
                u.hp = 0;
            }
        stepSim(sim, content);
        runner.check("миссия 208: победа после уничтожения врагов",
              sim.outcome == MissionOutcome::Win);
    }

    // 19. Миссия 114: усиление Талабрука и победа после его гибели.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::BossPatch;
        sim.enemiesAtStart = 1;
        sim.units.clear();
        sim.buildings.clear();

        UnitState p;
        p.id = sim.nextUnitId++;
        p.type = 4;
        p.owner = 0;
        p.hp = 100;
        p.alive = true;
        sim.units.push_back(p);

        UnitState boss;
        boss.id = sim.nextUnitId++;
        boss.type = 15;
        boss.owner = 1;
        boss.hp = 50;
        boss.alive = true;
        sim.units.push_back(boss);

        stepSim(sim, content);
        const int bossDamage = effectiveShot(sim, content, boss);
        runner.check("миссия 114: патч активирован, урон варлока = 200",
              sim.bossPatched && bossDamage == 200);

        for (UnitState& u : sim.units)
            if (u.owner == 1) {
                u.alive = false;
                u.hp = 0;
            }
        stepSim(sim, content);
        const int normalDamage = effectiveShot(sim, content, boss);
        runner.check("миссия 114: после гибели босса патч снят и победа",
              !sim.bossPatched && normalDamage == 2 &&
                  sim.outcome == MissionOutcome::Win);
    }

    // 19a. Реальные JSON миссий 113/114/208: условие приходит из файла,
    // а не выставляется тестом вручную.
    {
        auto loadMission = [](const char* path, Content& out) {
            return data::loadGameContent("assets/manifest.json", path, out)
                .empty();
        };

        Content m113;
        const bool loaded113 =
            loadMission("assets/levels/level_human_13.json", m113);
        bool condition113 = false;
        bool trigger113 = false;
        if (loaded113) {
            SimState sim = initSim(m113, simSeed);
            condition113 =
                m113.levelFile.end == EndCondition::WaveActivation &&
                sim.endCondition == EndCondition::WaveActivation;
            if (condition113) {
                sim.aiEnabled = 1;
                sim.outcome = MissionOutcome::None;
                sim.tick = 5;
                sim.ai[sim.aiSide()].waveTimer = 41;
                stepSim(sim, m113);
                trigger113 = sim.waveActivated &&
                             sim.waveActivationOffset == 16;
            }
        }
        runner.check(
            "реальный JSON 113: условие и активация волны",
            loaded113 && condition113 && trigger113);

        Content m208;
        const bool loaded208 =
            loadMission("assets/levels/level_kung_08.json", m208);
        bool condition208 = false;
        bool trigger208 = false;
        if (loaded208) {
            SimState sim = initSim(m208, simSeed);
            condition208 =
                m208.levelFile.end == EndCondition::TimedAssault &&
                sim.endCondition == EndCondition::TimedAssault;
            if (condition208) {
                sim.aiEnabled = 1;
                sim.outcome = MissionOutcome::None;
                sim.tick = SimState::kTimedAssaultStartTick - 1;
                stepSim(sim, m208);
                const bool before = !sim.timedAssault;
                stepSim(sim, m208);
                int attacking208 = 0;
                for (const UnitState& u : sim.units) {
                    if (!u.alive || u.owner == 1) continue;
                    if (u.aiRole == AiRole::Attacker ||
                        u.aiRole == AiRole::ClericAttack ||
                        u.aiRole == AiRole::WizardAttack)
                        ++attacking208;
                }
                trigger208 = before && sim.timedAssault &&
                             attacking208 ==
                                 SimState::kTimedAssaultBatchSize &&
                             sim.ai[0].alert == 0;
            }
        }
        runner.check(
            "реальный JSON 208: условие и штурм с 03:00",
            loaded208 && condition208 && trigger208);

        Content m114;
        const bool loaded114 =
            loadMission("assets/levels/level_human_14.json", m114);
        bool condition114 = false;
        bool patched114 = false;
        bool identity114 = false;
        bool removed114 = false;
        if (loaded114) {
            SimState sim = initSim(m114, simSeed);
            condition114 =
                m114.levelFile.end == EndCondition::BossPatch &&
                sim.endCondition == EndCondition::BossPatch;
            if (condition114) {
                sim.aiEnabled = 1;
                sim.outcome = MissionOutcome::None;
                stepSim(sim, m114);
                patched114 = sim.bossPatched;
                int bossId = -1;
                UnitState bossCopy;
                bool haveBoss = false;
                for (const UnitState& u : sim.units)
                    if (u.alive && u.owner != sim.playerSide &&
                        u.type == 15)
                        bossId = u.id;
                if (const UnitState* boss = sim.findUnit(bossId)) {
                    bossCopy = *boss;
                    haveBoss = true;
                    identity114 = isTalabrukBoss(sim, boss->type);
                    patched114 =
                        patched114 && effectiveShot(sim, m114, *boss) == 200;
                } else {
                    patched114 = false;
                }
                for (UnitState& u : sim.units)
                    if (u.owner != sim.playerSide) {
                        u.alive = false;
                        u.hp = 0;
                    }
                for (BuildingState& b : sim.buildings)
                    if (b.alive && b.owner != sim.playerSide) {
                        b.alive = false;
                        b.hp = 0;
                    }
                stepSim(sim, m114);
                removed114 =
                    !sim.bossPatched && haveBoss &&
                    !isTalabrukBoss(sim, bossCopy.type) &&
                    effectiveShot(sim, m114, bossCopy) == 2 &&
                    sim.outcome == MissionOutcome::Win;
            }
        }
        runner.check(
            "реальный JSON 114: условие, патч, имя/портрет и снятие",
            loaded114 && condition114 && patched114 && identity114 &&
                removed114);
    }

    // 19b. Стартовые hARC/kARC восьми миссий: игрок читает h*, ИИ — k*.
    {
        struct ArcherStart {
            const char* path;
            int playerSide;
            int hArc;
            int kArc;
        };
        const ArcherStart starts[] = {
            {"assets/levels/level_human_12.json", 0, 1, 1},
            {"assets/levels/level_human_13.json", 0, 1, 1},
            {"assets/levels/level_human_14.json", 0, 0, 2},
            {"assets/levels/level_human_16.json", 0, 1, 1},
            {"assets/levels/level_kung_08.json", 1, 0, 2},
            {"assets/levels/level_kung_12.json", 1, 1, 1},
            {"assets/levels/level_kung_14.json", 1, 2, 0},
            {"assets/levels/level_kung_16.json", 1, 1, 1},
        };
        bool allStarts = true;
        for (const ArcherStart& s : starts) {
            Content mission;
            if (!data::loadGameContent("assets/manifest.json", s.path,
                                       mission).empty()) {
                allStarts = false;
                continue;
            }
            SimState sim = initSim(mission, simSeed);
            const int hArc = mission.limits.sides[0].archer;
            const int kArc = mission.limits.sides[1].archer;
            const bool rowOk =
                sim.playerSide == s.playerSide && hArc == s.hArc &&
                kArc == s.kArc &&
                sim.research[sim.playerSide].archer == hArc &&
                sim.research[sim.aiSide()].archer == kArc;
            if (!rowOk) {
                allStarts = false;
                std::printf("  archer start %s: h=%d k=%d player=%d "
                            "researchP=%d researchAI=%d\n",
                            s.path, hArc, kArc, sim.playerSide,
                            sim.research[sim.playerSide].archer,
                            sim.research[sim.aiSide()].archer);
            }
        }
        runner.check("cARC: стартовые hARC/kARC восьми миссий", allStarts);
    }

    // 19c. start.known_spells: явные стартовые уровни во всех 32 миссиях.
    {
        std::vector<LevelFile> levels;
        const std::string scanErr =
            data::scanLevels(content.manifest, levels);
        bool allExplicit = scanErr.empty() && levels.size() == 32;
        bool allApplied = allExplicit;
        for (const LevelFile& lf : levels) {
            json::Value root;
            std::string jsonErr;
            int knownCleric = -1;
            int knownWizard = -1;
            int maxCleric = 0;
            int maxWizard = 0;
            bool dataOk = false;
            if (json::parseFile(lf.path, root, jsonErr)) {
                const json::Value* start = root.find("start");
                const json::Value* known =
                    start ? start->find("known_spells") : nullptr;
                const json::Value* params = root.find("params");
                if (known && known->isObject() && params) {
                    const char* capC =
                        lf.campaign == "kung" ? "kmaxC" : "hmaxC";
                    const char* capW =
                        lf.campaign == "kung" ? "kmaxW" : "hmaxW";
                    dataOk =
                        json::intInRange(*known, "cleric", 0, 3,
                                         knownCleric) &&
                        json::intInRange(*known, "wizard", 0, 3,
                                         knownWizard) &&
                        json::intInRange(*params, capC, 0, 3,
                                         maxCleric) &&
                        json::intInRange(*params, capW, 0, 3,
                                         maxWizard) &&
                        knownCleric <= maxCleric &&
                        knownWizard <= maxWizard;
                }
            }
            if (!dataOk) {
                allExplicit = false;
                std::printf(
                    "  known_spells data %s: cleric=%d wizard=%d\n",
                    lf.path.c_str(), knownCleric, knownWizard);
            }

            Content mission;
            if (!data::loadGameContent("assets/manifest.json", lf.path,
                                       mission).empty()) {
                allApplied = false;
                std::printf("  known_spells load %s failed\n",
                            lf.path.c_str());
                continue;
            }
            SimState sim = initSim(mission, simSeed);
            const int player = sim.playerSide;
            const int expectedCleric = std::min(
                mission.limits.sides[player].maxCleric,
                mission.levelFile.knownCleric);
            const int expectedWizard = std::min(
                mission.limits.sides[player].maxWizard,
                mission.levelFile.knownWizard);
            const int aiCleric = mission.limits.sides[1].maxCleric;
            const int aiWizard = mission.limits.sides[1].maxWizard;
            const bool rowOk =
                sim.research[player].cleric == expectedCleric &&
                sim.research[player].wizard == expectedWizard &&
                sim.research[sim.aiSide()].cleric == aiCleric &&
                sim.research[sim.aiSide()].wizard == aiWizard;
            if (!rowOk) {
                allApplied = false;
                std::printf(
                    "  known_spells apply %s: player=%d/%d ai=%d/%d "
                    "expected=%d/%d ai=%d/%d\n",
                    lf.path.c_str(), sim.research[player].cleric,
                    sim.research[player].wizard,
                    sim.research[sim.aiSide()].cleric,
                    sim.research[sim.aiSide()].wizard,
                    expectedCleric, expectedWizard, aiCleric,
                    aiWizard);
            }
        }
        runner.check(
            "start.known_spells: явные значения во всех 32 миссиях",
            allExplicit);
        runner.check(
            "start.known_spells: применяются к игроку, ИИ не меняют",
            allApplied);
    }

    // 26. Софтлок: есть здание, но нет юнитов и денег на рабочего.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::Standard;
        sim.enemiesAtStart = 0;
        sim.triggers.clear();
        sim.units.clear();
        sim.buildings.clear();

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 10;
        mainBld.cy = 10;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);

        const int moneyIdx = content.resources.moneyIndex;
        // Убираем стартовые ресурсы карты, чтобы сценарий был детерминирован.
        const int startCash = sim.pools[0].amount(0, moneyIdx);
        if (startCash > 0) {
            const std::pair<int, int> clearCash[1] = {{moneyIdx, startCash}};
            sim.pools[0].spend(0, clearCash);
        }
        // Денег хватает на рабочего — поражения быть не должно.
        const int workerCost = content.rules.unit(0)
                                   ? content.rules.unit(0)->hireCost
                                   : 400;
        sim.pools[0].add(0, moneyIdx, workerCost);
        sim.tick = 1;
        stepSim(sim, content);
        runner.check("софтлок: с деньгами на рабочего игра продолжается",
              sim.outcome == MissionOutcome::None);

        // Забираем деньги: нанять некого и не на что.
        const std::pair<int, int> spendAll[1] = {{moneyIdx, workerCost}};
        sim.pools[0].spend(0, spendAll);
        stepSim(sim, content);
        runner.check("софтлок: без юнитов и денег наступает поражение",
              sim.outcome == MissionOutcome::Lose);
    }

    // 33. Добыча по H/G не видит неразведанные ресурсы в тумане войны.
    {
        Content fogRes = content;
        fogRes.map.width = 20;
        fogRes.map.height = 20;
        fogRes.map.tiles.assign(20 * 20, 1);
        fogRes.map.tiles[15 * 20 + 15] = 63;   // дерево в глубине тумана

        SimState sim = initSim(fogRes, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 3 * kCellUnits + kCellUnits / 2;
        w.y = 3 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        FogState fog;
        runner.check("туман: слой 20x20 готов", initFog(fog, 20, 20));
        updateFog(fog, sim, fogRes, 0);

        const std::vector<int> group{w.id};
        runner.check("туман: приказ H/G игнорирует неразведанный лес",
              orderGroupHarvest(sim, fogRes, group, false, &fog) == 0 &&
                  !orderHarvest(sim, fogRes, w.id, false, &fog) &&
                  !orderHarvestAt(sim, fogRes, w.id, 15, 15, false, &fog));

        fogReveal(fog, 15, 15, 2);
        runner.check("туман: после разведки приказ H/G принят",
              orderGroupHarvest(sim, fogRes, group, false, &fog) == 1);

        // Режим «туман войны выключен»: без текущего обзора разведанная
        // клетка уже не visible, но после копирования seen→visible видна,
        // а никогда не разведанная остаётся скрытой.
        SimState noVision = sim;
        noVision.units.clear();
        FogState explored = fog;
        updateFog(explored, noVision, fogRes, 0);
        runner.check("туман: без обзора разведанная клетка не видна",
              !fogVisible(explored, 15, 15) && fogSeen(explored, 15, 15));
        fogUseExploredAsVisible(explored);
        runner.check("туман: режим разведанного — seen становится видимым",
              fogVisible(explored, 15, 15) &&
                  !fogVisible(explored, 10, 10) &&
                  !fogSeen(explored, 10, 10));
    }

    // 34. Регрессия: 4-байтовый UTF-8 в FontAtlas и O(1)-индекс SimState.
    {
        FontAtlas font;
        // "А😀Б" = 3 символа (2 + 4 + 2 = 8 байт), при scale=1 ширина 3*8 = 24.
        const int wEmoji = font.textWidth("А😀Б", 1);
        // Обрезанный в конце 4-байтовый символ не должен выходить за границу.
        const std::string truncated = std::string("А") + "\xF0\x9F";
        const int wTrunc = font.textWidth(truncated, 1);
        runner.check("шрифт: 4-байтовый UTF-8 считается одним глифом",
              wEmoji == 24 && wTrunc == 16);
        runner.check("шрифт: fitText обрезает UTF-8 по границам символов",
              font.fitText("АБВГ", 16.0f, 1) == "АБ" &&
                  font.fitText("ABCDEF", 15.0f, 1) == "A" &&
                  font.fitText("Текст", 0.0f, 1).empty());

        SimState idxSim = initSim(content, simSeed);
        idxSim.units.clear();
        for (int i = 0; i < 5; ++i) {
            UnitState u;
            u.id = 100 + i * 3;
            u.type = 4;
            u.alive = true;
            idxSim.units.push_back(u);
        }
        idxSim.nextUnitId = 113;
        runner.check("sim: O(1)-поиск findUnit находит по id",
              idxSim.findUnit(106) != nullptr &&
                  idxSim.findUnit(106)->id == 106);
        // Удаляем элемент из середины и проверяем инвалидацию индекса.
        idxSim.units.erase(idxSim.units.begin() + 1);
        runner.check("sim: findUnit перестраивается после erase",
              idxSim.findUnit(103) == nullptr &&
                  idxSim.findUnit(112) != nullptr &&
                  idxSim.findUnit(112)->id == 112);
    }

    // 35. Регрессия: порядок веток исследований в saveGame соответствует tech.json.
    {
        SimState sim = initSim(content, simSeed);
        sim.research[0].archer = 1;
        sim.research[0].blade = 2;
        sim.research[0].shield = 3;
        sim.research[0].horse = 1;
        sim.research[0].cleric = 2;
        sim.research[0].wizard = 3;
        sim.research[0].development = 4;

        const std::string path = testTempPath("core_test_research_order.json");
        TempPathGuard tempGuard1(path, false);
        auto saveR = data::saveGame(sim, content, path);
        runner.check("сейв: сохранение веток исследований", saveR.has_value());

        json::Value root;
        std::string perr;
        const bool parsed = json::parseFile(path, root, perr);
        const json::Value* payload = parsed ? root.find("payload") : nullptr;
        const json::Value* res = payload ? payload->find("research") : nullptr;
        const bool rawOrderOk =
            res && res->isArray() && !res->items().empty() &&
            res->items()[0].items().size() == 7 &&
            res->items()[0].items()[0].asInt() == 1 &&   // archer
            res->items()[0].items()[1].asInt() == 2 &&   // blade
            res->items()[0].items()[2].asInt() == 3;     // shield
        runner.check("сейв: порядок веток в JSON [archer, blade, shield, ...]",
              rawOrderOk);

        Content copy = content;
        SimState loaded;
        auto loadR = data::loadGame(loaded, copy, path);
        runner.check("сейв: загрузка восстановила уровни веток",
              loadR && loaded.research[0].archer == 1 &&
                  loaded.research[0].blade == 2 &&
                  loaded.research[0].shield == 3 &&
                  loaded.research[0].development == 4);
        std::filesystem::remove(utf8Path(path));
    }

    // 35в. Сейв подземелья W3: загрузка поверх поверхностного контента
    // должна синхронизировать map.tilesetJson, иначе resolveTile примет
    // дверь 61 за одиночный лес и вернёт 384 (нет тайла — чёрный проём).
    {
        Content w3 = content;
        w3.levelFile.biome = Biome::Desert;
        w3.levelFile.mapType = MapType::Underground;
        w3.map.tilesetJson = "{\"id\":\"w3land\"}";
        const int w = w3.map.width;
        const int doorX = 3;
        const int doorY = 3;
        for (int y = doorY - 1; y <= doorY + 1; ++y)
            for (int x = doorX - 1; x <= doorX + 1; ++x)
                w3.map.tiles[std::size_t(y) * std::size_t(w) +
                            std::size_t(x)] = 1;
        w3.map.tiles[std::size_t(doorY) * std::size_t(w) +
                     std::size_t(doorX)] = 61;

        SimState sim = initSim(content, simSeed);
        const std::string path =
            testTempPath("core_test_w3_tileset_save.json");
        TempPathGuard guard(path, false);
        auto saveR = data::saveGame(sim, w3, path);

        Content overwritten = content;
        overwritten.tilesetId = "w4land";
        overwritten.map.tilesetJson = "{\"id\":\"w4land\"}";
        SimState loaded;
        auto loadR = data::loadGame(loaded, overwritten, path);
        const bool ok =
            saveR && loadR &&
            overwritten.tilesetId == "w3land" &&
            overwritten.map.tilesetJson.find("w3land") !=
                std::string::npos &&
            resolveTile(overwritten.map, doorX, doorY) == 61;
        runner.check(
            "сейв: W3-подземелье сохраняет tilesetJson — дверь 61 не 384",
            ok);
        std::filesystem::remove(utf8Path(path));
    }

    // 35б. Сейв: отложенный груз рабочего и очередь руин.
    {
        SimState sim = initSim(content, simSeed);
        if (!sim.units.empty()) {
            UnitState& u = sim.units.front();
            u.stashedCarryType = 7;
            u.stashedCarryKind = 1;
            u.stashedCarryAmount = 3;
            u.stashedHarvestX = 12;
            u.stashedHarvestY = 13;
            u.stashedHarvestOriginX = 11;
            u.stashedHarvestOriginY = 10;
            u.stashedHarvestMine = true;

            BuildingState razed;
            razed.id = sim.nextBuildingId++;
            razed.type = sim.buildings.empty() ? 0 : sim.buildings.front().type;
            razed.owner = 1;
            razed.cx = 20;
            razed.cy = 21;
            razed.size = 3;
            razed.hp = 0;
            razed.buildProgress = 2;
            razed.stock = 4;
            razed.alive = false;
            razed.canceled = true;
            sim.razedBuildings.push_back(razed);

            const int unitId = u.id;
            const std::string path =
                testTempPath("core_test_stashed_cargo.json");
            TempPathGuard tempGuard2(path, false);
            auto saveR = data::saveGame(sim, content, path);
            Content copy = content;
            SimState loaded;
            auto loadR = data::loadGame(loaded, copy, path);
            const UnitState* lu = loaded.findUnit(unitId);
            const bool cargoOk =
                saveR.has_value() && loadR.has_value() && lu &&
                lu->stashedCarryType == 7 && lu->stashedCarryKind == 1 &&
                lu->stashedCarryAmount == 3 &&
                lu->stashedHarvestX == 12 && lu->stashedHarvestY == 13 &&
                lu->stashedHarvestOriginX == 11 &&
                lu->stashedHarvestOriginY == 10 &&
                lu->stashedHarvestMine;
            runner.check("сейв: отложенный груз рабочего восстановлен", cargoOk);

            const bool razedOk =
                loaded.razedBuildings.size() == 1 &&
                loaded.razedBuildings[0].id == razed.id &&
                loaded.razedBuildings[0].cx == 20 &&
                loaded.razedBuildings[0].cy == 21 &&
                loaded.razedBuildings[0].buildProgress == 2 &&
                loaded.razedBuildings[0].stock == 4 &&
                loaded.razedBuildings[0].canceled;
            runner.check("сейв: очередь руин восстановлена", razedOk);
            std::filesystem::remove(utf8Path(path));
        }
    }

    // 36. Пространственный индекс клеток и смена биома.
    {
        SimState occSim = initSim(content, simSeed);
        occSim.units.clear();

        UnitState u1;
        u1.id = 10;
        u1.type = 4;
        u1.owner = 0;
        u1.x = 8 * kCellUnits + kCellUnits / 2;
        u1.y = 9 * kCellUnits + kCellUnits / 2;
        u1.alive = true;
        occSim.units.push_back(u1);
        occSim.rebuildOccupancy();

        const int firstIdx = occSim.firstUnitAtCell(8, 9);
        runner.check("occupancy: юнит найден в клетке (8,9)",
              firstIdx == 0 && occSim.units[std::size_t(firstIdx)].id == 10 &&
                  occSim.firstUnitAtCell(9, 9) == -1);

        // Перемещаем юнита и перестраиваем индекс.
        occSim.units[0].x = 9 * kCellUnits + kCellUnits / 2;
        occSim.rebuildOccupancy();
        runner.check("occupancy: после сдвига старая клетка пуста, новая занята",
              occSim.firstUnitAtCell(8, 9) == -1 &&
                  occSim.firstUnitAtCell(9, 9) == 0);

        // Проверка загрузки рамок и координат для зимнего биома (w4land).
        auto w4RectsR = loadTileRects("assets/data/tile_rects.json", "w4land");
        auto w4FramesR =
            loadBuildingFrames("assets/data/building_frames.json", "w4land");
        runner.check("биом: смена на w4land загружает tile_rects и building_frames",
                     w4RectsR && w4FramesR &&
                         !w4RectsR->byTile.empty() &&
                         !w4FramesR->byTile.empty());
        auto w3RectsR = loadTileRects("assets/data/tile_rects.json", "w3land");
        bool w3RectsOk = false;
        if (w3RectsR && w3RectsR->byTile.size() >= 385) {
            const TileRects& r = *w3RectsR;
            int valid = 0;
            for (const TileRect& t : r.byTile)
                if (t.valid()) ++valid;
            w3RectsOk =
                valid == 98 && r.byTile[5].y == 176 &&
                r.byTile[88].x == 64 && r.byTile[88].y == 176 &&
                r.byTile[89].y == 160 && r.byTile[112].y == 176 &&
                r.byTile[113].x == 16 && r.byTile[113].y == 80 &&
                r.byTile[127].y == 144 && !r.byTile[62].valid() &&
                r.byTile[383].valid() && r.byTile[383].y == 16 &&
                !r.byTile[384].valid();
        }
        runner.check("тайлы W3: оригинальные координаты подземелья",
                     w3RectsOk);
    }

    // 37. Прогресс исследования на кнопке в меню здания.
    {
        SimState resSim = initSim(content, simSeed);
        resSim.pools[0].add(0, content.resources.moneyIndex, 5000);
        resSim.research[0].archer = 0;

        int sawmillId = -1;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "sawmill") sawmillId = bi.id;

        if (sawmillId >= 0) {
            const int bId = debugBuildBuilding(resSim, content, 0, sawmillId, 18, 18);
            std::string why;
            const bool started = requestResearch(resSim, content, 0, 0, &why);
            for (int t = 0; t < 75; ++t) stepSim(resSim, content);

            const std::vector<CmdButton> cmds =
                buildCommands(resSim, content, {}, bId, 0);
            bool foundResBtn = false;
            for (const CmdButton& cb : cmds) {
                if (cb.kind == CmdKind::Research && cb.arg == 0) {
                    foundResBtn = !cb.enabled &&
                                  cb.disabledReason == "идёт исследование" &&
                                  cb.progress > 0.45f && cb.progress < 0.55f;
                }
            }
            runner.check("панель: кнопка исследования показывает прогресс (~50%)",
                  started && foundResBtn);
        }
    }

    // 37а. Цены исследования коней по оригиналу: 350 / 750 / 1500.
    {
        const int horseBranch = 3;
        const int expectedCost[3] = {350, 750, 1500};
        const int expectedTime[3] = {100, 150, 200};
        const int moneyIdx = content.resources.moneyIndex;
        SimState horseSim = initSim(content, simSeed);
        horseSim.pools[0].add(0, moneyIdx, 5000);
        horseSim.research[0].horse = 0;
        if (horseSim.researchTicks.size() < 14)
            horseSim.researchTicks.assign(14, 0);
        horseSim.researchTicks[std::size_t(horseBranch)] = 0;
        bool sequenceOk = true;
        for (int lvl = 0; lvl < 3; ++lvl) {
            const int before =
                horseSim.pools[0].amount(0, moneyIdx);
            std::string why;
            const bool started = requestResearch(
                horseSim, content, 0, horseBranch, &why);
            const int after = horseSim.pools[0].amount(0, moneyIdx);
            if (!started || before - after != expectedCost[lvl] ||
                horseSim.researchTicks[std::size_t(horseBranch)] !=
                    expectedTime[lvl])
                sequenceOk = false;
            // Завершаем уровень сразу, чтобы проверить следующий тариф.
            horseSim.researchTicks[std::size_t(horseBranch)] = 0;
            ++horseSim.research[0].horse;
        }
        runner.check("кони: цена исследований 350/750/1500", sequenceOk);
        const int fullBefore =
            horseSim.pools[0].amount(0, moneyIdx);
        std::string fullWhy;
        const bool fullStarted = requestResearch(
            horseSim, content, 0, horseBranch, &fullWhy);
        runner.check(
            "кони: после третьего уровня новый приказ отклоняется",
            !fullStarted &&
                horseSim.pools[0].amount(0, moneyIdx) == fullBefore);

        SimState poor = initSim(content, simSeed);
        poor.research[0].horse = 1;
        if (poor.researchTicks.size() < 14)
            poor.researchTicks.assign(14, 0);
        poor.researchTicks[std::size_t(horseBranch)] = 0;
        const int balance = poor.pools[0].amount(0, moneyIdx);
        if (balance > 0) poor.pools[0].add(0, moneyIdx, -balance);
        poor.pools[0].add(0, moneyIdx, 749);
        std::string poorWhy;
        const bool poorStarted = requestResearch(
            poor, content, 0, horseBranch, &poorWhy);
        runner.check(
            "кони: нехватка денег не запускает исследование",
            !poorStarted &&
                poor.pools[0].amount(0, moneyIdx) == 749 &&
                poor.researchTicks[std::size_t(horseBranch)] == 0 &&
                poor.research[0].horse == 1);
    }

    // 40b. Лимиты исследований: максимум ветки и лимит миссии.
    {
        Content capContent = content;
        capContent.limits.valid = true;
        capContent.limits.sides[0].maxCleric = 0;
        capContent.limits.sides[0].maxWizard = 1;
        runner.check("researchCap: лук — 2",
                     researchCap(capContent.tech, capContent.limits, 0,
                                 "archer") == 2);
        runner.check("researchCap: развитие — 3 (по tech.json)",
                     researchCap(capContent.tech, capContent.limits, 0,
                                 "development") == 3);
        runner.check("researchCap: магия при лимите 0 запрещена",
                     researchCap(capContent.tech, capContent.limits, 0,
                                 "cleric_spells") == 0);
        runner.check("researchCap: волшебник при лимите 1",
                     researchCap(capContent.tech, capContent.limits, 0,
                                 "wizard_spells") == 1);

        SimState capSim = initSim(capContent, simSeed);
        capSim.pools[0].add(0, capContent.resources.moneyIndex, 5000);
        std::string capWhy;
        runner.check("исследование: маг при лимите 0 не запускается",
                     !requestResearch(capSim, capContent, 0, 4, &capWhy));

        SimState maxSim = initSim(content, simSeed);
        maxSim.pools[0].add(0, content.resources.moneyIndex, 5000);
        maxSim.research[0].archer = 2;
        int sawmillId = -1;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "sawmill") sawmillId = bi.id;
        if (sawmillId >= 0) {
            const int bId =
                debugBuildBuilding(maxSim, content, 0, sawmillId, 18, 18);
            bool maxButtonDisabled = false;
            for (const CmdButton& cb :
                 buildCommands(maxSim, content, {}, bId, 0)) {
                if (cb.kind == CmdKind::Research && cb.arg == 0) {
                    maxButtonDisabled =
                        !cb.enabled &&
                        cb.disabledReason == "ветка изучена полностью";
                }
            }
            runner.check("панель: лук 2 — кнопка следующего уровня закрыта",
                         maxButtonDisabled);
        }
        std::string maxWhy;
        runner.check("исследование: лук 2 не запускает уровень 3",
                     !requestResearch(maxSim, content, 0, 0, &maxWhy));

        maxSim.research[0].blade = 2;
        std::string bladeWhy;
        runner.check("исследование: клинок 2 не запускает уровень 3",
                     !requestResearch(maxSim, content, 0, 1, &bladeWhy));
        maxSim.research[0].shield = 2;
        std::string shieldWhy;
        runner.check("исследование: щит 2 не запускает уровень 3",
                     !requestResearch(maxSim, content, 0, 2, &shieldWhy));
        maxSim.research[0].horse = 3;
        std::string horseWhy;
        runner.check("исследование: кони 3 не запускают уровень 4",
                     !requestResearch(maxSim, content, 0, 3, &horseWhy));
        maxSim.research[0].development = 3;
        std::string devWhy;
        runner.check("исследование: развитие 3 не запускает уровень 4",
                     !requestResearch(maxSim, content, 0, 6, &devWhy));

        Content spellCap = content;
        spellCap.limits.valid = true;
        spellCap.limits.sides[0].maxCleric = 1;
        spellCap.limits.sides[0].maxWizard = 1;
        SimState spellSim = initSim(spellCap, simSeed);
        spellSim.pools[0].add(0, spellCap.resources.moneyIndex, 5000);
        spellSim.research[0].cleric = 1;
        std::string clericWhy;
        runner.check("исследование: священник не идёт выше лимита 1",
                     !requestResearch(spellSim, spellCap, 0, 4, &clericWhy));
        spellSim.research[0].wizard = 1;
        std::string wizardWhy;
        runner.check("исследование: волшебник не идёт выше лимита 1",
                     !requestResearch(spellSim, spellCap, 0, 5, &wizardWhy));
    }

    // 41. Кликабельные плашки Избы и две строки «Пища / Люди».
    {
        int hutType = -1;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "hut") hutType = bi.id;
        const int side = content.mission.human;
        SimState sim = initSim(content, simSeed);
        int hutId = -1;
        for (const BuildingState& b : sim.buildings) {
            const BuildingInfo* bi = content.rules.building(b.type);
            if (b.alive && b.owner == side && bi && bi->key == "hut") {
                hutId = b.id;
                break;
            }
        }
        if (hutId < 0 && hutType >= 0) {
            BuildingState hut;
            hut.id = sim.nextBuildingId++;
            hut.type = hutType;
            hut.owner = side;
            hut.alive = true;
            hut.hp = 100;
            hut.buildProgress = 0;
            sim.buildings.push_back(hut);
            hutId = hut.id;
        }
        if (hutId >= 0) {
            const std::vector<CmdButton> cmds =
                buildCommands(sim, content, {}, hutId, side);
            std::string foodStr;
            std::string peopleStr;
            int otherNonEmpty = 0;
            for (const CmdButton& cb : cmds) {
                if (cb.kind == CmdKind::Info) {
                    if (cb.infoKind == 0 && foodStr.empty()) foodStr = cb.name;
                    if (cb.infoKind == 1 && peopleStr.empty()) peopleStr = cb.name;
                } else if (cb.kind != CmdKind::None) {
                    ++otherNonEmpty;
                }
            }

            int houses = 0;
            for (const BuildingState& b : sim.buildings) {
                if (!b.alive || b.owner != side || b.buildProgress > 0)
                    continue;
                const BuildingInfo* bi = content.rules.building(b.type);
                if (bi && (bi->key == "hut" || bi->key == "shack")) ++houses;
            }
            int expectedPeople = 0;
            for (const UnitState& u : sim.units)
                if (u.alive && u.owner == side && u.type < 18) ++expectedPeople;
            for (const BuildingState& b : sim.buildings) {
                if (!b.alive || b.owner != side) continue;
                if (b.produceType >= 0 && b.produceType < 18) ++expectedPeople;
                for (int qt : b.queue)
                    if (qt < 18) ++expectedPeople;
            }
            auto fmt2 = [](int v) {
                return (v < 10 && v >= 0 ? "0" : "") + std::to_string(v);
            };
            runner.check("панель избы: две строки «Пища / Люди», без лишних кнопок",
                  foodStr == "Пища: " + fmt2(4 * houses + 1) &&
                      peopleStr == "Люди: " + fmt2(expectedPeople) &&
                      otherNonEmpty == 0);

            // Проверяем, что drawCommands возвращает 6 прямоугольников клика
            // (иначе клик по плашке «Люди» проваливался бы мимо панели).
            FontAtlas dummyFont;
            UnitAtlas dummyUnits;
            TileAtlas dummyTiles;
            HudState dummyHud;
            const std::vector<SDL_FRect> rects = drawCommands(
                nullptr, dummyFont, dummyUnits, dummyTiles, cmds,
                gUi.panel.buildingButtons, 1000.0f, 0.0f, 3.75f, 0, 0,
                dummyHud);
            runner.check("панель избы: drawCommands возвращает 6 прямоугольников клика",
                  rects.size() == 6);
        }
    }

    // 47. Отмена исследования: кнопка в 6-м слоте и возврат золота.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int moneyIdx = content.resources.moneyIndex;
        sim.pools[side].add(side, moneyIdx, 5000);
        sim.research[side].archer = 0;

        int sawmillId = -1;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "sawmill") sawmillId = bi.id;

        if (sawmillId >= 0) {
            const int bId =
                debugBuildBuilding(sim, content, side, sawmillId, 18, 18);
            const int moneyBefore = sim.pools[side].amount(side, moneyIdx);
            std::string why;
            const bool started =
                requestResearch(sim, content, side, 0, &why);
            for (int t = 0; t < 20; ++t) stepSim(sim, content);

            const std::vector<CmdButton> cmds =
                buildCommands(sim, content, {}, bId, side);
            const bool hasCancelBtn =
                cmds.size() == 6 && cmds[5].kind == CmdKind::Cancel &&
                cmds[5].arg == 0 && cmds[5].enabled;
            runner.check("отмена исследования: кнопка «Отмена» в 6-м слоте здания",
                  started && hasCancelBtn);

            const bool canceled = cancelResearch(sim, content, side, 0);
            const std::vector<CmdButton> cmdsAfter =
                buildCommands(sim, content, {}, bId, side);
            bool btnReEnabled = false;
            for (const CmdButton& cb : cmdsAfter) {
                if (cb.kind == CmdKind::Research && cb.arg == 0 && cb.enabled)
                    btnReEnabled = true;
            }
            runner.check("отмена исследования: таймер сброшен, золото возвращено",
                  canceled && sim.researchTicks[side * 7 + 0] == 0 &&
                      sim.pools[side].amount(side, moneyIdx) == moneyBefore &&
                      btnReEnabled);
        }
    }

    // 48. Демо-битва: нет поражения, защитники и штурмующие кунги.
    {
        SimState demo = initSim(content, simSeed);
        demo.aiEnabled = 1;
        demo.ai[0].alert = 1;
        demo.ai[1].alert = 1;
        demo.playerSide = -1;
        demo.units.clear();
        demo.buildings.clear();
        stepSim(demo, content);
        runner.check("демо-битва: нет поражения при пустом поле и playerSide=-1",
              demo.outcome == MissionOutcome::None);
        demo = initSim(content, simSeed);
        demo.aiEnabled = 1;
        demo.ai[0].alert = 1;
        demo.ai[1].alert = 1;
        demo.playerSide = -1;
        demo.units.clear();

        // На 5-м тике должен сработать начальный спавн.
        for (int t = 0; t < 10; ++t) stepSim(demo, content);
        int defenders = 0;
        int attackers = 0;
        bool allAttackersAdvance = true;
        for (const UnitState& u : demo.units) {
            if (!u.alive) continue;
            if (u.owner == 0) ++defenders;
            if (u.owner == 1) {
                ++attackers;
                if (u.aiRole != AiRole::Attacker &&
                    u.aiRole != AiRole::ClericAttack &&
                    u.aiRole != AiRole::WizardAttack)
                    allAttackersAdvance = false;
            }
        }
        runner.check("демо-битва: миссия не завершается поражением при playerSide=-1",
              demo.outcome == MissionOutcome::None);
        runner.check("демо-битва: спавнятся защитники замка и штурмующие кунги",
              defenders == 10 && attackers == 10 && allAttackersAdvance);

        for (int t = 0; t < 300; ++t) stepSim(demo, content);
        int defendersAfter = 0;
        int attackersAfter = 0;
        for (const UnitState& u : demo.units) {
            if (!u.alive) continue;
            if (u.owner == 0) ++defendersAfter;
            if (u.owner == 1) ++attackersAfter;
        }
        runner.check("демо-битва: лимит вялотекущей битвы соблюдён (<=10 и <=10)",
              defendersAfter <= 10 && attackersAfter <= 10);

        for (UnitState& u : demo.units)
            if (u.owner != 0) u.alive = false;
        demo.ai[0].alert = 0;
        demo.ai[1].alert = 0;
        for (UnitState& u : demo.units) {
            if (u.owner != 0) continue;
            u.targetId = -1;
            u.targetBuildingId = -1;
            if (u.action == UnitAction::Attack) u.action = UnitAction::Idle;
        }
        bool patrolOrdered = false;
        for (int t = 0; t < 120; ++t) {
            stepSim(demo, content);
            for (const UnitState& u : demo.units)
                if (u.alive && u.owner == 0 &&
                    u.action == UnitAction::Move)
                    patrolOrdered = true;
        }
        runner.check("демо-битва: защитники патрулируют вдоль стен замка",
              patrolOrdered);

        // Классы демо-волн: серия прогонов с разными зёрнами.
        int humBowOrMelee = 0;
        int humTotal = 0;
        bool humTypesValid = true;
        int kungMeleeOrBow = 0;
        int kungTotal = 0;
        bool kungTypesValid = true;

        for (std::uint32_t s = 1; s <= 12; ++s) {
            SimState classSim = initSim(content, simSeed + s);
            classSim.aiEnabled = 1;
            classSim.ai[0].alert = 1;
            classSim.ai[1].alert = 1;
            classSim.playerSide = -1;
            classSim.units.clear();
            for (int t = 0; t < 6; ++t) stepSim(classSim, content);
            for (const UnitState& u : classSim.units) {
                if (!u.alive) continue;
                if (u.owner == 0) {
                    ++humTotal;
                    if (u.type == 3 || u.type == 4) ++humBowOrMelee;
                    if (u.type != 3 && u.type != 4 && u.type != 5 &&
                        u.type != 6 && u.type != 8)
                        humTypesValid = false;
                } else if (u.owner == 1) {
                    ++kungTotal;
                    if (u.type == 12 || u.type == 13) ++kungMeleeOrBow;
                    if (u.type != 12 && u.type != 13 && u.type != 14 &&
                        u.type != 15 && u.type != 17)
                        kungTypesValid = false;
                }
            }
        }
        runner.check("демо-битва: классы людей из {3,4,5,6,8}, преобладают лучники/пехота",
              humTotal > 0 && humTypesValid &&
                  humBowOrMelee * 2 >= humTotal);
        runner.check("демо-битва: классы кунгов из {12,13,14,15,17}, преобладают воины/стрелки",
              kungTotal > 0 && kungTypesValid &&
                  kungMeleeOrBow * 2 >= kungTotal);

        // Спавн и разведение демо-битвы не оставляют двух бойцов в одной
        // клетке (иначе кунги «ходят кучей»).
        SimState spawnCheck = initSim(content, simSeed);
        spawnCheck.aiEnabled = 1;
        spawnCheck.ai[0].alert = 1;
        spawnCheck.ai[1].alert = 1;
        spawnCheck.playerSide = -1;
        spawnCheck.units.clear();
        for (int t = 0; t < 6; ++t) stepSim(spawnCheck, content);
        bool uniqueCells = true;
        int spawnedAttackers = 0;
        for (std::size_t i = 0; i < spawnCheck.units.size(); ++i) {
            const UnitState& a = spawnCheck.units[i];
            if (!a.alive) continue;
            if (a.owner == 1) ++spawnedAttackers;
            const int ax = a.x / kCellUnits;
            const int ay = a.y / kCellUnits;
            for (std::size_t j = i + 1; j < spawnCheck.units.size(); ++j) {
                const UnitState& b = spawnCheck.units[j];
                if (!b.alive || b.owner != a.owner) continue;
                if (b.x / kCellUnits == ax && b.y / kCellUnits == ay)
                    uniqueCells = false;
            }
        }
        runner.check("демо-битва: спавн и разведение не оставляют юнитов в одной клетке",
              uniqueCells && spawnedAttackers > 0);
    }

    // 52. Миссия 1 (BuildSevenHouses): победа строго при 7 достроенных избах.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::BuildSevenHouses;
        sim.units.clear();
        sim.buildings.clear();

        int hutType = 8;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "hut") hutType = bi.id;

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        for (int i = 0; i < 6; ++i) {
            BuildingState b;
            b.id = sim.nextBuildingId++;
            b.type = hutType;
            b.owner = 0;
            b.hp = 100;
            b.buildProgress = 0;
            b.alive = true;
            sim.buildings.push_back(b);
        }

        BuildingState b7;
        b7.id = sim.nextBuildingId++;
        b7.type = hutType;
        b7.owner = 0;
        b7.hp = 100;
        b7.buildProgress = 25;
        b7.alive = true;
        sim.buildings.push_back(b7);

        stepSim(sim, content);
        runner.check(
            "миссия BuildSevenHouses: 6 готовых + 1 недострой не дают победу",
            sim.outcome == MissionOutcome::None);

        sim.buildings.back().buildProgress = 0;
        stepSim(sim, content);
        runner.check("миссия BuildSevenHouses: 7 готовых изб приносят победу",
                     sim.outcome == MissionOutcome::Win);
    }

    // 52б. Подземелье (CaveExit): выход героя и его гибель.
    {
        Content cave = content;
        cave.map.width = 16;
        cave.map.height = 16;
        cave.map.tiles.assign(16 * 16, 1);
        cave.map.tiles[10 * 16 + 12] = 5;

        SimState sim = initSim(cave, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::CaveExit;
        sim.units.clear();
        sim.buildings.clear();

        UnitState guard;
        guard.id = sim.nextUnitId++;
        guard.type = 4;
        guard.owner = 0;
        guard.x = 5 * kCellUnits + kCellUnits / 2;
        guard.y = 5 * kCellUnits + kCellUnits / 2;
        guard.hp = 100;
        guard.alive = true;
        sim.units.push_back(guard);

        UnitState hero;
        hero.id = sim.nextUnitId++;
        hero.type = 22;
        hero.owner = 0;
        hero.x = 8 * kCellUnits + kCellUnits / 2;
        hero.y = 10 * kCellUnits + kCellUnits / 2;
        hero.hp = 100;
        hero.alive = true;
        const int heroId = hero.id;
        sim.units.push_back(hero);

        stepSim(sim, cave);
        runner.check(
            "миссия CaveExit: до выхода игра продолжается, герой отмечен",
            sim.outcome == MissionOutcome::None && sim.caveHeroSeen);

        if (UnitState* h = sim.findUnit(heroId)) {
            h->x = 12 * kCellUnits + kCellUnits / 2;
            h->y = 10 * kCellUnits + kCellUnits / 2;
        }
        stepSim(sim, cave);
        runner.check("миссия CaveExit: выход героя на тайл 5 даёт победу",
                     sim.outcome == MissionOutcome::Win);

        sim.outcome = MissionOutcome::None;
        if (UnitState* h = sim.findUnit(heroId)) {
            h->alive = false;
            h->hp = 0;
        }
        stepSim(sim, cave);
        runner.check(
            "миссия CaveExit: гибель героя при живых войсках даёт поражение",
            sim.outcome == MissionOutcome::Lose);
    }
}


int runCoreTests(Content& content, std::uint32_t simSeed, int shard) {
    CoreTestRunner r;
    // Шарды 1..4 — только тяжёлые боевые сценарии; остальные секции
    // остаются в базовом тесте core.
    if (shard < 0 || shard == 0) {
        runCoreDataTests(content, simSeed, r);
        runCoreEconomyTests(content, simSeed, r);
        runCoreCombatTests(content, simSeed, r);
        std::vector<data::SaveSlotInfo> slots;
        data::SaveSlotInfo older;
        older.exists = true;
        older.path = "saves/save_slot1.json";
        older.savedAt = 100;
        older.tick = 900;
        slots.push_back(older);
        data::SaveSlotInfo broken;
        broken.exists = true;
        broken.broken = true;
        broken.path = "saves/save_slot2.json";
        broken.savedAt = 400;
        slots.push_back(broken);
        data::SaveSlotInfo fresh;
        fresh.exists = true;
        fresh.path = "saves/quicksave_2.json";
        fresh.savedAt = 300;
        fresh.tick = 50;
        slots.push_back(fresh);
        data::SaveSlotInfo emptySlot;
        emptySlot.path = "saves/save_slot3.json";
        emptySlot.savedAt = 500;
        slots.push_back(emptySlot);
        const data::SaveSlotInfo picked = data::latestSaveSlotFrom(slots);
        r.check("меню: Продолжить выбирает самый свежий валидный сейв",
                picked.exists && picked.path == "saves/quicksave_2.json");
        const data::SaveSlotInfo nonePicked =
            data::latestSaveSlotFrom({});
        r.check("меню: без сохранений Продолжить недоступно",
                !nonePicked.exists && nonePicked.path.empty());

        // Все ИИ-юниты, не только маги: упёршийся в союзника боец просит
        // его сойти с маршрута; блокер временно уходит в боковую нишу.
        Content yieldContent = content;
        yieldContent.map.width = 16;
        yieldContent.map.height = 16;
        yieldContent.map.tiles.assign(16 * 16, 1);
        SimState ys = initSim(yieldContent, simSeed + 31000u);
        ys.units.clear();
        ys.buildings.clear();
        ys.aiEnabled = 0;
        ys.playerSide = 0;
        ys.outcome = MissionOutcome::None;
        ys.grid.blocked.assign(16 * 16, 1);
        for (int x = 0; x < 16; ++x)
            ys.grid.blocked[5 * 16 + x] = 0;   // коридор-строка 5
        ys.grid.blocked[6 * 16 + 4] = 0;       // ниша под блокером (4,5)
        UnitState mover;
        mover.id = ys.nextUnitId++;
        mover.type = 13;
        mover.owner = 1;
        mover.aiRole = AiRole::Attacker;
        mover.x = 3 * kCellUnits + kCellUnits / 2;
        mover.y = 5 * kCellUnits + kCellUnits / 2;
        mover.hp = 70;
        mover.alive = true;
        const int moverId = mover.id;
        ys.units.push_back(mover);
        UnitState blocker;
        blocker.id = ys.nextUnitId++;
        blocker.type = 13;
        blocker.owner = 1;
        blocker.aiRole = AiRole::Guard;
        blocker.homeX = 12;
        blocker.homeY = 5;
        blocker.x = 12 * kCellUnits + kCellUnits / 2;
        blocker.y = 5 * kCellUnits + kCellUnits / 2;
        blocker.hp = 70;
        blocker.alive = true;
        const int blockerId = blocker.id;
        ys.units.push_back(blocker);
        ys.rebuildOccupancy();
        const bool yieldStart = orderMove(ys, moverId, 8, 5, false);
        stepSim(ys, yieldContent);
        // Блокер встаёт на путь уже после того, как идущий получил маршрут.
        if (UnitState* b = ys.findUnit(blockerId)) {
            b->x = 4 * kCellUnits + kCellUnits / 2;
            b->y = 5 * kCellUnits + kCellUnits / 2;
        }
        ys.rebuildOccupancy();
        bool yieldRequested = false;
        bool moverPassed = false;
        for (int t = 0; t < 400; ++t) {
            stepSim(ys, yieldContent);
            const UnitState* b = ys.findUnit(blockerId);
            const UnitState* m = ys.findUnit(moverId);
            if (b && b->makeWayTicks > 0) yieldRequested = true;
            if (m && m->x / kCellUnits == 8 && m->y / kCellUnits == 5)
                moverPassed = true;
        }
        const UnitState* bEnd = ys.findUnit(blockerId);
        r.check("ИИ: любой юнит просит союзника уступить проход",
                yieldStart && yieldRequested && moverPassed && bEnd &&
                    bEnd->x / kCellUnits == 4 && bEnd->y / kCellUnits == 6);

        DebugMenuGesture gesture;
        bool opened = false;
        for (int i = 0; i < 4; ++i)
            opened = gesture.press(1000u + std::uint64_t(i) * 100u) || opened;
        const bool fourNotEnough = !opened && gesture.presses == 4;
        opened = gesture.press(1400u) || opened;
        r.check("клавиши: пять нажатий debug_menu подряд открывают отладку",
                fourNotEnough && opened && gesture.presses == 0);
        gesture.reset();
        for (int i = 0; i < 4; ++i)
            (void)gesture.press(5000u + std::uint64_t(i) * 100u);
        const bool expired = !gesture.press(7500u);
        r.check("клавиши: пауза больше 2 секунд сбрасывает жест отладки",
                expired && gesture.presses == 1);
        r.check("меню: строка версии содержит «Релизная версия» и дату сборки",
                mainMenuBuildLabel().find("Релизная версия · сборка ") == 0);
        r.check("меню: дата сборки выводится в формате ДД.ММ.ГГГГ",
                formatBuildDate("Dec  3 2026") == "03.12.2026" &&
                    formatBuildDate("Feb  9 2027") == "09.02.2027" &&
                    formatBuildDate("bad") == "дата неизвестна");
        UnitState waitProbe;
        for (int i = 0; i < 12; ++i) enterAccessWait(waitProbe, 15);
        r.check("ожидание доступа: backoff ограничен 4 секундами",
                waitProbe.accessRetry == 200 && waitProbe.timer == 200);
        UnitState waitProbeMax;
        enterAccessWait(waitProbeMax, 200);
        enterAccessWait(waitProbeMax, 200);
        r.check("ожидание доступа: база 4 секунды не превышается",
                waitProbeMax.accessRetry == 200 && waitProbeMax.timer == 200);
        UnitState waitProbeMid;
        enterAccessWait(waitProbeMid, 100);
        enterAccessWait(waitProbeMid, 100);
        r.check("ожидание доступа: 2 секунды растут до предела 4 секунды",
                waitProbeMid.accessRetry == 200 && waitProbeMid.timer == 200);
        const UnitSprite* catapultKung = content.catalog.byId(16);
        const UnitSprite* catapultHuman = content.catalog.byId(7);
        r.check(
            "спрайт: катапульта кунгов едет по направлению движения",
            catapultKung && unitSpriteDirection(4) == 4 &&
                unitFrameIndex(*catapultKung, unitSpriteDirection(4), 0,
                               false) == 8);
        r.check(
            "спрайт: катапульта людей едет по направлению движения",
            catapultHuman && unitSpriteDirection(6) == 6 &&
                unitFrameIndex(*catapultHuman, unitSpriteDirection(6), 0,
                               false) == 12);
        bool catapultAttackFrames = catapultKung && catapultHuman;
        for (int d = 0; d < 8 && catapultAttackFrames; ++d) {
            catapultAttackFrames =
                unitFrameIndex(*catapultKung, d, 0, true) == 16 + d &&
                unitFrameIndex(*catapultHuman, d, 0, true) == 16 + d;
        }
        r.check("спрайт: кадры выстрела катапульт по всем направлениям",
                catapultAttackFrames);
        UnitState recovery;
        recovery.attackPhase = 2;
        recovery.attackTicksLeft = 31;
        const bool poseStart =
            unitAttackRecoveryPoseVisible(recovery, 31, 10);
        recovery.attackTicksLeft = 22;   // прошло 9 из 10 тиков позы
        const bool poseLast = unitAttackRecoveryPoseVisible(recovery, 31, 10);
        recovery.attackTicksLeft = 21;   // поза закончилась
        const bool poseEnd = unitAttackRecoveryPoseVisible(recovery, 31, 10);
        r.check("спрайт: поза выстрела катапульты держится после вылета",
                poseStart && poseLast && !poseEnd);
        const UnitStats* raiseWizard = content.rules.unit(6);
        const UnitStats* raiseNecro = content.rules.unit(14);
        const UnitStats* raiseWarlock = content.rules.unit(15);
        r.check("данные: поднимать скелетов может только некромант",
                raiseWizard && raiseNecro && raiseWarlock &&
                    !raiseWizard->canRaise && raiseNecro->canRaise &&
                    !raiseWarlock->canRaise);
        const UnitStats* cavalry = content.rules.unit(8);
        const UnitStats* grunver = content.rules.unit(17);
        r.check("данные: обзор всадника и грюнвера — 3 клетки",
                cavalry && grunver && cavalry->scan == 3 &&
                    grunver->scan == 3);
    }
    runCoreSquadTests(content, simSeed, r, shard);
    if (shard < 0 || shard == 0)
        runCoreMissionTests(content, simSeed, r);
    std::printf("итог: %s\n",
                r.fails == 0 ? "аудит ядра пройден" : "ЕСТЬ ОШИБКИ");
    return r.fails == 0 ? 0 : 1;
}

}  // namespace br
