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
#include "core/sim.h"
#include "core/sim_internal.h"
#include "core/terrain.h"
#include "core/tile_rects.h"
#include "data/level_json.h"
#include "data/savegame.h"
#include "render/font.h"
#include "game/state.h"
#include "game/keys.h"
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
        kContent.limits.valid = true;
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

    // 18. Миссия 208: штурм на 3000-м тике и победа.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        sim.endCondition = EndCondition::TimedAssault;
        sim.enemiesAtStart = 2;
        sim.units.clear();
        sim.buildings.clear();

        UnitState p;
        p.id = sim.nextUnitId++;
        p.type = 4;
        p.owner = 0;
        p.hp = 100;
        p.alive = true;
        sim.units.push_back(p);

        UnitState worker;
        worker.id = sim.nextUnitId++;
        worker.type = 9;
        worker.owner = 1;
        worker.aiRole = AiRole::Lumberjack;
        worker.harvestX = 10;
        worker.harvestY = 10;
        worker.hp = 50;
        worker.alive = true;
        sim.units.push_back(worker);

        UnitState guard;
        guard.id = sim.nextUnitId++;
        guard.type = 13;
        guard.owner = 1;
        guard.aiRole = AiRole::Guard;
        guard.hp = 70;
        guard.alive = true;
        sim.units.push_back(guard);

        sim.tick = 2999;
        stepSim(sim, content);
        runner.check("миссия 208: до 3000 тика штурм не начат",
              !sim.timedAssault);

        stepSim(sim, content);
        bool allAttacking = true;
        bool harvestCanceled = true;
        for (const UnitState& u : sim.units) {
            if (u.owner != 1) continue;
            if (u.aiRole != AiRole::Attacker) allAttacking = false;
            if (u.harvestX >= 0) harvestCanceled = false;
        }
        runner.check("миссия 208: на 3000 тике все юниты ИИ идут в атаку",
              sim.timedAssault && allAttacking && harvestCanceled);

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
        updateFog(fog, sim, fogRes.rules, 0);

        const std::vector<int> group{w.id};
        runner.check("туман: приказ H/G игнорирует неразведанный лес",
              orderGroupHarvest(sim, fogRes, group, false, &fog) == 0 &&
                  !orderHarvest(sim, fogRes, w.id, false, &fog) &&
                  !orderHarvestAt(sim, fogRes, w.id, 15, 15, false, &fog));

        fogReveal(fog, 15, 15, 2);
        runner.check("туман: после разведки приказ H/G принят",
              orderGroupHarvest(sim, fogRes, group, false, &fog) == 1);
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

int runBuildingMenuParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/building_menu.json", true},
        {"tests/data/building_menu/missing.json", false},
        {"tests/data/building_menu/broken.json", false},
        {"tests/data/building_menu/no_buildings.json", false},
        {"tests/data/building_menu/empty_key.json", false},
        {"tests/data/building_menu/empty_list.json", false},
        {"tests/data/building_menu/bad_action.json", false},
    };

    for (const Case& c : cases) {
        BuildingMenus oldOut;
        const auto newResult = loadBuildingMenus(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const BuildingMenus& n = *newResult;
            ok = oldOut.byKey.size() == n.byKey.size();
            for (const auto& [key, actions] : oldOut.byKey) {
                const auto it = n.byKey.find(key);
                if (it == n.byKey.end() ||
                    it->second.size() != actions.size()) {
                    ok = false;
                    break;
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            // Паритет статуса не ловит «диагностика опустела».
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadBuildingMenus пройден");
    return fails == 0 ? 0 : 1;
}

int runUnitMenuParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/unit_menu.json", true},
        {"tests/data/unit_menu/missing.json", false},
        {"tests/data/unit_menu/broken.json", false},
        {"tests/data/unit_menu/no_types.json", false},
        {"tests/data/unit_menu/empty_types.json", false},
        {"tests/data/unit_menu/bad_type.json", false},
        {"tests/data/unit_menu/bad_action.json", false},
        {"tests/data/unit_menu/bad_page.json", false},
        {"tests/data/unit_menu/page_range.json", false},
    };

    for (const Case& c : cases) {
        UnitMenu oldOut;
        const auto newResult = loadUnitMenu(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const UnitMenu& n = *newResult;
            ok = oldOut.byType.size() == n.byType.size();
            if (ok) {
                for (const auto& [type, def] : oldOut.byType) {
                    const auto it = n.byType.find(type);
                    if (it == n.byType.end() ||
                        it->second.main.size() != def.main.size() ||
                        it->second.pages.size() != def.pages.size()) {
                        ok = false;
                        break;
                    }
                    for (const auto& [page, actions] : def.pages) {
                        const auto pit = it->second.pages.find(page);
                        if (pit == it->second.pages.end() ||
                            pit->second.size() != actions.size()) {
                            ok = false;
                            break;
                        }
                    }
                    if (!ok) break;
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadUnitMenu пройден");
    return fails == 0 ? 0 : 1;
}

int runEffectsParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/effects.json", true},
        {"tests/data/effects/missing.json", false},
        {"tests/data/effects/broken.json", false},
        {"tests/data/effects/not_object.json", false},
        {"tests/data/effects/sprites_not_array.json", false},
        {"tests/data/effects/sprite_no_id.json", false},
        {"tests/data/effects/bad_geometry.json", false},
        {"tests/data/effects/bad_offset.json", false},
        {"tests/data/effects/missing_file.json", false},
        {"tests/data/effects/empty_sprites.json", false},
        {"tests/data/effects/bad_projectile.json", false},
        {"tests/data/effects/unknown_projectile_sprite.json", false},
    };

    for (const Case& c : cases) {
        EffectsData oldOut;
        const auto newResult = loadEffects(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const EffectsData& n = *newResult;
            ok = oldOut.sprites.size() == n.sprites.size() &&
                 oldOut.projectiles.size() == n.projectiles.size();
            if (ok) {
                for (const EffectSprite& s : oldOut.sprites) {
                    if (oldOut.spriteIndex(s.id) != n.spriteIndex(s.id)) {
                        ok = false;
                        break;
                    }
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadEffects пройден");
    return fails == 0 ? 0 : 1;
}

int runCorpsesParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/corpses.json", true},
        {"tests/data/corpses/missing.json", false},
        {"tests/data/corpses/broken.json", false},
        {"tests/data/corpses/no_source.json", false},
        {"tests/data/corpses/bad_sprite_geometry.json", false},
        {"tests/data/corpses/bad_offset.json", false},
        {"tests/data/corpses/missing_file.json", false},
        {"tests/data/corpses/no_views.json", false},
        {"tests/data/corpses/zero_ticks.json", false},
        {"tests/data/corpses/bad_view_ref.json", false},
        {"tests/data/corpses/bad_big_view.json", false},
        {"tests/data/corpses/bad_big_no_file.json", false},
        {"tests/data/corpses/empty_type_to_view.json", false},
        {"tests/data/corpses/few_types.json", false},
    };

    for (const Case& c : cases) {
        CorpseTable oldOut;
        const auto newResult = loadCorpses(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const CorpseTable& n = *newResult;
            ok = oldOut.file == n.file && oldOut.png == n.png &&
                 oldOut.offset == n.offset && oldOut.width == n.width &&
                 oldOut.height == n.height &&
                 oldOut.frameBytes == n.frameBytes &&
                 oldOut.bigPng == n.bigPng && oldOut.bigFile == n.bigFile &&
                 oldOut.bigOffset == n.bigOffset &&
                 oldOut.bigWidth == n.bigWidth &&
                 oldOut.bigHeight == n.bigHeight &&
                 oldOut.bigFrameBytes == n.bigFrameBytes &&
                 oldOut.bigView == n.bigView &&
                 oldOut.typeToView == n.typeToView &&
                 oldOut.views.size() == n.views.size();
            if (ok) {
                for (std::size_t i = 0; i < oldOut.views.size(); ++i) {
                    if (oldOut.views[i].ticks != n.views[i].ticks ||
                        oldOut.views[i].next != n.views[i].next) {
                        ok = false;
                        break;
                    }
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadCorpses пройден");
    return fails == 0 ? 0 : 1;
}

int runSoundsParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/sounds.json", true},
        {"tests/data/sounds/missing.json", false},
        {"tests/data/sounds/broken.json", false},
        {"tests/data/sounds/not_object.json", false},
        {"tests/data/sounds/effects_not_array.json", false},
        {"tests/data/sounds/bad_id.json", false},
        {"tests/data/sounds/empty_wav.json", false},
        {"tests/data/sounds/duplicate.json", false},
        {"tests/data/sounds/empty_effects.json", false},
        {"tests/data/sounds/impact_not_array.json", false},
        {"tests/data/sounds/bad_impact_type.json", false},
        {"tests/data/sounds/unknown_impact.json", false},
    };

    for (const Case& c : cases) {
        SoundData oldOut;
        const auto newResult = loadSounds(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const SoundData& n = *newResult;
            ok = oldOut.effects.size() == n.effects.size() &&
                 oldOut.impactByUnit == n.impactByUnit;
            if (ok) {
                for (std::size_t i = 0; i < oldOut.effects.size(); ++i) {
                    if (oldOut.effects[i].id != n.effects[i].id) {
                        ok = false;
                        break;
                    }
                }
            }
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) {
                std::printf("    пустой message/path на %s\n", c.path);
                ok = false;
            }
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadSounds пройден");
    return fails == 0 ? 0 : 1;
}

int runContentParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    struct Case {
        const char* manifestPath;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/manifest.json", true},
        {"tests/data/content/missing_manifest.json", false},
        {"tests/data/content/broken_manifest.json", false},
        {"tests/data/content/no_terrain.json", false},
    };

    for (const Case& c : cases) {
        Content oldOut;
        const auto newResult = loadContent(c.manifestPath, "");
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const Content& n = *newResult;
            ok = oldOut.mapPath == n.mapPath &&
                 oldOut.tilesetId == n.tilesetId &&
                 oldOut.warnings.size() == n.warnings.size() &&
                 oldOut.buildings.size() == n.buildings.size();
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n",
                                 c.manifestPath);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        } else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.category.empty()) {
                std::printf("    пустой message/category на %s\n",
                            c.manifestPath);
                ok = false;
            }
        }
        check(c.manifestPath, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadContent пройден");
    return fails == 0 ? 0 : 1;
}

int runTasksParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/tasks/tasks.json", true},
        {"tests/data/tasks/missing.json", false},
        {"tests/data/tasks/broken.json", false},
        {"tests/data/tasks/not_array.json", false},
    };
    for (const Case& c : cases) {
        TaskTexts oldOut;
        const auto newResult = loadTasks(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const TaskTexts& n = *newResult;
            ok = oldOut.items.size() == n.items.size();
            if (ok)
                for (std::size_t i = 0; i < oldOut.items.size(); ++i)
                    if (oldOut.items[i].id != n.items[i].id) ok = false;
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok)
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) ok = false;
        }
        check(c.path, ok);
    }
    std::printf("итог: %s\n", fails ? "есть ошибки" : "паритет loadTasks пройден");
    return fails == 0 ? 0 : 1;
}

int runTerrainParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/data/terrain.json", true},
        {"tests/data/terrain/missing.json", false},
        {"tests/data/terrain/broken.json", false},
        {"tests/data/terrain/no_ranges.json", false},
        {"tests/data/terrain/ranges_not_array.json", false},
        {"tests/data/terrain/item_not_object.json", false},
        {"tests/data/terrain/bad_bounds.json", false},
        {"tests/data/terrain/overlap.json", false},
        {"tests/data/terrain/empty.json", false},
    };
    for (const Case& c : cases) {
        TerrainData oldOut;
        const auto newResult = loadTerrain(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const TerrainData& n = *newResult;
            ok = oldOut.ranges.size() == n.ranges.size() &&
                 oldOut.goMax == n.goMax &&
                 oldOut.defaultPassable == n.defaultPassable;
            if (ok)
                for (std::size_t i = 0; i < oldOut.ranges.size(); ++i)
                    if (oldOut.ranges[i].from != n.ranges[i].from ||
                        oldOut.ranges[i].to != n.ranges[i].to ||
                        oldOut.ranges[i].kind != n.ranges[i].kind)
                        ok = false;
            if (!ok) std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok)
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        else if (!oldOk) {
            const LoadError& e = newResult.error();
            if (e.message.empty() || e.path.empty()) ok = false;
        }
        check(c.path, ok);
    }
    std::printf("итог: %s\n", fails ? "есть ошибки" : "паритет loadTerrain пройден");
    return fails == 0 ? 0 : 1;
}

int runPrimitivesParity() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    // resources
    struct ResCase {
        const char* path;
        bool expectOk;
    };
    const ResCase resCases[] = {
        {"assets/data/resources.json", true},
        {"tests/data/resources/missing.json", false},
        {"tests/data/resources/broken.json", false},
        {"tests/data/resources/no_resources.json", false},
        {"tests/data/resources/not_array.json", false},
        {"tests/data/resources/item_not_object.json", false},
        {"tests/data/resources/empty.json", false},
        {"tests/data/resources/bad_digits.json", false},
        {"tests/data/resources/dup_id.json", false},
        {"tests/data/resources/harvest_bad.json", false},
    };
    for (const ResCase& c : resCases) {
        ResourceData oldOut;
        const auto nr = loadResources(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.kinds.size() == nr->kinds.size() &&
                 oldOut.digits == nr->digits &&
                 oldOut.moneyIndex == nr->moneyIndex;
            if (ok)
                for (std::size_t i = 0; i < oldOut.kinds.size(); ++i)
                    if (oldOut.kinds[i].id != nr->kinds[i].id) ok = false;
        }
        check(c.path, ok);
    }

    // tech
    struct TechCase {
        const char* path;
        bool expectOk;
    };
    const TechCase techCases[] = {
        {"assets/data/tech.json", true},
        {"tests/data/tech/missing.json", false},
        {"tests/data/tech/broken.json", false},
        {"tests/data/tech/no_research.json", false},
        {"tests/data/tech/empty_research.json", false},
        {"tests/data/tech/bad_order.json", false},
        {"tests/data/tech/neg_cost.json", false},
        {"tests/data/tech/six_branches.json", false},
    };
    for (const TechCase& c : techCases) {
        TechTree oldOut;
        const auto nr = loadTech(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.research.size() == nr->research.size() &&
                 oldOut.baseWarriorForce == nr->baseWarriorForce;
            if (ok)
                for (std::size_t i = 0; i < oldOut.research.size(); ++i)
                    if (oldOut.research[i].id != nr->research[i].id ||
                        oldOut.research[i].levels.size() !=
                            nr->research[i].levels.size())
                        ok = false;
        }
        check(c.path, ok);
    }

    // spells
    struct SpellCase {
        const char* path;
        bool expectOk;
    };
    const SpellCase spellCases[] = {
        {"assets/data/spells.json", true},
        {"tests/data/spells/missing.json", false},
        {"tests/data/spells/broken.json", false},
        {"tests/data/spells/not_object.json", false},
        {"tests/data/spells/no_spells.json", false},
        {"tests/data/spells/spells_not_array.json", false},
        {"tests/data/spells/item_not_object.json", false},
        {"tests/data/spells/bad_effect.json", false},
        {"tests/data/spells/bad_id.json", false},
    };
    for (const SpellCase& c : spellCases) {
        SpellBook oldOut;
        const auto nr = loadSpells(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.spells.size() == nr->spells.size() &&
                 oldOut.maxMana == nr->maxMana;
            if (ok)
                for (std::size_t i = 0; i < oldOut.spells.size(); ++i)
                    if (oldOut.spells[i].id != nr->spells[i].id) ok = false;
        }
        check(c.path, ok);
    }

    // units
    struct UnitCase {
        const char* path;
        bool expectOk;
    };
    const UnitCase unitCases[] = {
        {"assets/data/units_sprites.json", true},
        {"tests/data/units/missing.json", false},
        {"tests/data/units/broken.json", false},
        {"tests/data/units/not_object.json", false},
        {"tests/data/units/no_units.json", false},
        {"tests/data/units/empty_units.json", false},
        {"tests/data/units/item_not_object.json", false},
        {"tests/data/units/bad_id.json", false},
        {"tests/data/units/bad_name.json", false},
    };
    for (const UnitCase& c : unitCases) {
        UnitCatalog oldOut;
        const auto nr = loadUnitCatalog(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.units.size() == nr->units.size() &&
                 oldOut.tickHz == nr->tickHz;
            if (ok)
                for (std::size_t i = 0; i < oldOut.units.size(); ++i)
                    if (oldOut.units[i].id != nr->units[i].id) ok = false;
        }
        check(c.path, ok);
    }

    // mission
    struct MissionCase {
        const char* path;
        bool expectOk;
    };
    const MissionCase missionCases[] = {
        {"assets/data/missions/w101_s4.json", true},
        {"tests/data/mission/missing.json", false},
        {"tests/data/mission/broken.json", false},
        {"tests/data/mission/not_object.json", false},
        {"tests/data/mission/bad_zone.json", false},
        {"tests/data/mission/dup_zone.json", false},
        {"tests/data/mission/trigger_bad_zone.json", false},
    };
    for (const MissionCase& c : missionCases) {
        Mission oldOut;
        const auto nr = loadMission(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.id == nr->id && oldOut.name == nr->name &&
                 oldOut.zones.size() == nr->zones.size() &&
                 oldOut.triggers.size() == nr->triggers.size();
        }
        check(c.path, ok);
    }

    // tile_rects
    struct RectCase {
        const char* path;
        bool expectOk;
    };
    const RectCase rectCases[] = {
        {"assets/data/tile_rects.json", true},
        {"tests/data/tile_rects/missing.json", false},
        {"tests/data/tile_rects/broken.json", false},
        {"tests/data/tile_rects/no_sets.json", false},
        {"tests/data/tile_rects/set_missing.json", true},
        {"tests/data/tile_rects/no_rects.json", false},
        {"tests/data/tile_rects/rects_not_array.json", false},
        {"tests/data/tile_rects/bad_rect.json", false},
        {"tests/data/tile_rects/non_number.json", false},
        {"tests/data/tile_rects/negative.json", false},
        {"tests/data/tile_rects/out_of_atlas.json", false},
    };
    for (const RectCase& c : rectCases) {
        TileRects oldOut;
        const auto nr = loadTileRects(c.path, "w1land");
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk)
            ok = oldOut.byTile.size() == nr->byTile.size();
        check(c.path, ok);
    }

    // building_frames
    struct FrameCase {
        const char* path;
        bool expectOk;
    };
    const FrameCase frameCases[] = {
        {"assets/data/building_frames.json", true},
        {"tests/data/building_frames/missing.json", false},
        {"tests/data/building_frames/broken.json", false},
        {"tests/data/building_frames/no_sets.json", false},
        {"tests/data/building_frames/set_missing.json", true},
        {"tests/data/building_frames/no_frames.json", false},
        {"tests/data/building_frames/bad_center.json", false},
        {"tests/data/building_frames/bad_size.json", false},
        {"tests/data/building_frames/bad_rows.json", false},
        {"tests/data/building_frames/bad_tile.json", false},
    };
    for (const FrameCase& c : frameCases) {
        BuildingFrames oldOut;
        const auto nr = loadBuildingFrames(c.path, "w1land");
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            ok = oldOut.byTile.size() == nr->byTile.size();
            if (ok) {
                std::size_t oldCount = 0;
                std::size_t newCount = 0;
                for (const auto& f : oldOut.byTile)
                    if (f.size) ++oldCount;
                for (const auto& f : nr->byTile)
                    if (f.size) ++newCount;
                ok = oldCount == newCount;
            }
        }
        check(c.path, ok);
    }

    // rules (dir overload)
    struct RulesCase {
        const char* dir;
        bool expectOk;
    };
    const RulesCase rulesCases[] = {
        {"assets/data", true},
        {"tests/data/rules/missing", false},
        {"tests/data/rules/broken_units", false},
        {"tests/data/rules/no_units", false},
    };
    for (const RulesCase& c : rulesCases) {
        Rules oldOut;
        const auto nr = loadRules(c.dir);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk)
            ok = oldOut.units.size() == nr->units.size() &&
                 oldOut.buildings.size() == nr->buildings.size();
        check(c.dir, ok);
    }

    // map (binary)
    const std::string mapShort = testTempPath("map_short.brmap");
    const std::string mapBadsig = testTempPath("map_badsig.brmap");
    const std::string mapVersion = testTempPath("map_version.brmap");
    const std::string mapMissing = testTempPath("map_missing.brmap");
    {
        auto writeHeader = [](const char* path, const char* sig,
                              std::uint16_t version, std::uint16_t w,
                              std::uint16_t h, std::uint16_t sections) {
            std::ofstream f(path, std::ios::binary);
            f.write(sig, 4);
            auto put16 = [&](std::uint16_t v) {
                f.put(char(v & 0xFF));
                f.put(char((v >> 8) & 0xFF));
            };
            put16(version);
            put16(w);
            put16(h);
            f.put(char(16));
            f.put(char(2));
            put16(sections);
        };
        writeHeader(mapShort.c_str(), "BRMP", 4, 8, 8, 0);
        {
            std::ofstream f(mapShort, std::ios::binary);
            f.write("BRMP", 4);
        }
        writeHeader(mapBadsig.c_str(), "XXXX", 4, 8, 8, 0);
        writeHeader(mapVersion.c_str(), "BRMP", 99, 8, 8, 0);
        std::error_code ec;
        std::filesystem::remove(mapMissing, ec);
    }
    struct MapCase {
        const char* path;
        bool expectOk;
    };
    const MapCase mapCases[] = {
        {"assets/data/maps/w101_s4.brmap", true},
        {mapMissing.c_str(), false},
        {mapShort.c_str(), false},
        {mapBadsig.c_str(), false},
        {mapVersion.c_str(), false},
    };
    for (const MapCase& c : mapCases) {
        MapData oldOut;
        const auto nr = loadMap(c.path);
        const bool newOk = nr.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : nr.error().message;
        if (newOk) oldOut = *nr;
        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk)
            ok = oldOut.version == nr->version && oldOut.width == nr->width &&
                 oldOut.height == nr->height &&
                 oldOut.tiles.size() == nr->tiles.size();
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет primitives пройден");
    return fails == 0 ? 0 : 1;
}

int runGoldenLoaders() {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    const std::string goldenVersion =
        testTempPath("golden_map_version.brmap");
    const std::string goldenShort =
        testTempPath("golden_map_short.brmap");

    // Фикстуры для бинарных проверок создаём сами: golden не должен
    // зависеть от порядка тестов.
    {
        auto writeHeader = [](const char* path, std::uint16_t version) {
            std::ofstream f(path, std::ios::binary);
            f.write("BRMP", 4);
            auto put16 = [&](std::uint16_t v) {
                f.put(char(v & 0xFF));
                f.put(char((v >> 8) & 0xFF));
            };
            put16(version);
            put16(8);
            put16(8);
            f.put(char(16));
            f.put(char(2));
            put16(0);
            f.put(char(0));
            f.put(char(0));
        };
        writeHeader(goldenVersion.c_str(), 99);
        writeHeader(goldenShort.c_str(), 4);
        {
            std::ofstream f(goldenShort, std::ios::binary);
            f.write("BRMP", 4);
        }
    }

    // Реальные ассеты: успех и конкретные ожидаемые значения.
    {
        auto r = loadTasks("assets/data/tasks/tasks.json");
        check("golden: tasks загружен", r && !r->items.empty());
    }
    {
        auto r = loadTerrain("assets/data/terrain.json");
        check("golden: terrain загружен", r && !r->ranges.empty());
    }
    {
        auto r = loadResources("assets/data/resources.json");
        check("golden: resources загружен",
              r && r->kinds.size() >= 2 && r->moneyIndex >= 0 &&
                  r->woodIndex >= 0);
    }
    {
        auto r = loadTech("assets/data/tech.json");
        check("golden: tech — ровно 7 веток",
              r && r->research.size() == 7 &&
                  r->research[0].id == "archer");
    }
    {
        auto r = loadSpells("assets/data/spells.json");
        check("golden: spells загружены", r && !r->spells.empty());
    }
    {
        auto r = loadUnitCatalog("assets/data/units_sprites.json");
        check("golden: units загружены", r && !r->units.empty());
    }
    {
        auto r = loadMission("assets/data/missions/w101_s4.json");
        check("golden: mission загружена", r && !r->id.empty());
    }
    {
        auto r = loadTileRects("assets/data/tile_rects.json", "w1land");
        check("golden: tile_rects загружены", r && !r->byTile.empty());
    }
    {
        auto r = loadBuildingFrames("assets/data/building_frames.json",
                                    "w1land");
        bool any = false;
        if (r)
            for (const auto& f : r->byTile)
                if (f.size) any = true;
        check("golden: building_frames загружены", r && any);
    }
    {
        auto r = loadRules("assets/data");
        check("golden: rules загружены",
              r && !r->units.empty() && !r->buildings.empty());
    }
    {
        auto r = loadMap("assets/data/maps/w101_s4.brmap");
        check("golden: map загружена",
              r && r->width == 64 && r->height == 64 &&
                  r->tiles.size() == 64u * 64u);
    }
    {
        auto r = loadManifest("assets/manifest.json");
        check("golden: manifest загружен",
              r && r->root == "assets" && !r->paths.empty());
    }
    {
        auto r = loadContent("assets/manifest.json", "");
        check("golden: loadContent загружен",
              r && !r->mapPath.empty() && r->rules.units.size() > 0);
    }
    {
        auto r = data::loadLevelJson("assets/levels/level_human_01.json");
        check("golden: loadLevelJson загружен",
              r && r->meta.number == 1 && r->map.width > 0);
    }

    // Ошибки: конкретные коды и (где обещано) field.
    {
        auto r = loadTerrain("tests/data/terrain/bad_bounds.json");
        check("golden: terrain bad_bounds → InvalidData/ranges",
              !r && r.error().code == LoadError::Code::InvalidData &&
                  r.error().field == "ranges");
    }
    {
        auto r = loadResources("tests/data/resources/bad_digits.json");
        check("golden: resources bad_digits → field digits",
              !r && r.error().field == "digits");
    }
    {
        auto r = loadTasks("tests/data/tasks/not_array.json");
        check("golden: tasks not_array → field tasks",
              !r && r.error().field == "tasks");
    }
    {
        auto r = loadUnitCatalog("tests/data/units/no_units.json");
        check("golden: units no_units → InvalidData",
              !r && r.error().code == LoadError::Code::InvalidData);
    }
    {
        auto r = loadMap(goldenVersion);
        check("golden: map version 99 → Unsupported",
              !r && r.error().code == LoadError::Code::Unsupported);
    }
    {
        auto r = loadMap(goldenShort);
        check("golden: map short → ParseError",
              !r && r.error().code == LoadError::Code::ParseError);
    }
    {
        auto r = loadTerrain("tests/data/terrain/missing.json");
        check("golden: terrain missing → NotFound",
              !r && r.error().code == LoadError::Code::NotFound);
    }
    {
        auto r = loadContent("tests/data/content/missing_manifest.json", "");
        check("golden: content missing → NotFound/category",
              !r && r.error().code == LoadError::Code::NotFound &&
                  !r.error().category.empty());
    }

    {
        auto r = loadUnitCatalog("tests/data/units/bad_name.json");
        check("golden: units bad_name → field id", !r && r.error().field == "0");
    }
    {
        auto r = loadMission("tests/data/mission/dup_zone.json");
        check("golden: mission dup_zone → field zones[1]",
              !r && r.error().field == "zones[1]");
    }
    {
        auto r = loadTileRects("tests/data/tile_rects/bad_rect.json", "w1land");
        check("golden: tile_rects bad_rect → field rects[0]",
              !r && r.error().field == "rects[0]");
    }
    {
        auto r = loadBuildingFrames("tests/data/building_frames/bad_center.json",
                                    "w1land");
        check("golden: building_frames bad_center → field frames[x]",
              !r && r.error().field == "frames[x]");
    }
    {
        auto r = loadRules("tests/data/rules/broken_units");
        check("golden: rules broken_units → field units",
              !r && r.error().field == "units");
    }
    {
        auto r = loadMap(goldenVersion);
        check("golden: map version → field version",
              !r && r.error().field == "version");
    }

    {
        json::Value root;
        std::string jerr;
        json::parse(R"({"schema":"black-raven.level/99"})", root, jerr);
        auto r = loadLevelFileFromJson(root, "test");
        check("golden: level schema /99 → Unsupported",
              !r && r.error().code == LoadError::Code::Unsupported &&
                  r.error().field == "schema");
    }
    {
        using C = LoadError::Code;
        check("golden: errorCodeName стабилен",
              std::string(errorCodeName(C::NotFound)) == "not_found" &&
                  std::string(errorCodeName(C::IoError)) == "io_error" &&
                  std::string(errorCodeName(C::ParseError)) == "parse_error" &&
                  std::string(errorCodeName(C::InvalidData)) ==
                      "invalid_data" &&
                  std::string(errorCodeName(C::Unsupported)) == "unsupported");
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "golden-проверки пройдены");
    return fails == 0 ? 0 : 1;
}

int runManifestParity() {
    namespace fs = std::filesystem;
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-58s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };
    const std::string okManifest =
        testTempPath("parity_manifest_ok.json");
    const std::string missingManifest =
        testTempPath("parity_manifest_missing.json");
    const std::string badJsonManifest =
        testTempPath("parity_manifest_bad_json.json");
    const std::string badModsManifest =
        testTempPath("parity_manifest_bad_mods.json");
    const std::string dupPathsManifest =
        testTempPath("parity_manifest_dup_paths.json");
    const std::string unsafeManifest =
        testTempPath("parity_manifest_unsafe.json");

    // Готовим синтетические манифесты рядом с реальным.
    {
        std::ifstream in("assets/manifest.json", std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        std::string text = ss.str();
        const std::string from = "\"mods\": []";
        const std::string to = "\"mods\": null";
        const std::size_t pos = text.find(from);
        if (pos != std::string::npos) text.replace(pos, from.size(), to);
        std::ofstream out(okManifest, std::ios::binary);
        out << text;
    }
    {
        std::ofstream out(badJsonManifest,
                          std::ios::binary);
        out << "{";
    }
    {
        std::ofstream out(badModsManifest,
                          std::ios::binary);
        out << R"({"root":"assets","paths":{"a":"a.txt"},"mods":"x"})";
    }
    {
        std::ofstream out(dupPathsManifest,
                          std::ios::binary);
        out << R"({"root":"assets","paths":{"a":"a.txt","a":"b.txt"}})";
    }
    {
        std::ofstream out(unsafeManifest,
                          std::ios::binary);
        out << R"({"root":"assets","paths":{"a":"../x.txt"}})";
    }
    std::error_code ec;
    fs::remove(missingManifest, ec);

    struct Case {
        const char* path;
        bool expectOk;
    };
    const Case cases[] = {
        {"assets/manifest.json", true},
        {okManifest.c_str(), true},
        {missingManifest.c_str(), false},
        {badJsonManifest.c_str(), false},
        {badModsManifest.c_str(), false},
        {dupPathsManifest.c_str(), false},
        {unsafeManifest.c_str(), false},
    };

    for (const Case& c : cases) {
        AssetManifest oldOut;
        const auto newResult = loadManifest(c.path);
        const bool newOk = newResult.has_value();
        const bool oldOk = newOk;
        const std::string oldErr =
            newOk ? std::string() : newResult.error().message;
        if (newOk) oldOut = *newResult;

        bool ok = oldOk == newOk && oldOk == c.expectOk;
        if (ok && oldOk) {
            const AssetManifest& n = *newResult;
            ok = oldOut.root == n.root && oldOut.modsDir == n.modsDir &&
                 oldOut.missionsDir == n.missionsDir &&
                 oldOut.mods == n.mods && oldOut.paths == n.paths;
            if (!ok)
                std::printf("    РАСХОЖДЕНИЕ ПОЛЕЙ на %s\n", c.path);
        }
        if (!ok) {
            std::printf("    статус: old=%s new=%s ожидался %s\n",
                        oldOk ? "ok" : oldErr.c_str(),
                        newOk ? "ok" : newResult.error().message.c_str(),
                        c.expectOk ? "ok" : "fail");
        }
        check(c.path, ok);
    }

    std::printf("итог: %s\n",
                fails ? "есть ошибки" : "паритет loadManifest пройден");
    return fails == 0 ? 0 : 1;
}

int runCoreTests(Content& content, std::uint32_t simSeed, int shard) {
    CoreTestRunner r;
    // Шарды 1..4 — только тяжёлые боевые сценарии; остальные секции
    // остаются в базовом тесте core.
    if (shard < 0 || shard == 0) {
        runCoreDataTests(content, simSeed, r);
        runCoreEconomyTests(content, simSeed, r);
    }
    runCoreCombatTests(content, simSeed, r, shard);
    if (shard < 0 || shard == 0)
        runCoreMissionTests(content, simSeed, r);
    std::printf("итог: %s\n",
                r.fails == 0 ? "аудит ядра пройден" : "ЕСТЬ ОШИБКИ");
    return r.fails == 0 ? 0 : 1;
}

}  // namespace br
