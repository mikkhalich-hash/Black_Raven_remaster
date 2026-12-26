#include "game/core_tests_internal.h"
#include "game/test_temp.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/building_menu.h"
#include "core/file_io.h"
#include "core/json.h"
#include "core/level.h"
#include "core/level_file.h"
#include "core/mission.h"
#include "core/resources.h"
#include "core/sim.h"
#include "core/sim_internal.h"
#include "core/spells.h"
#include "core/terrain.h"
#include "core/tile_animations.h"
#include "core/tile_rects.h"
#include "core/unit_menu.h"
#include "data/level_json.h"
#include "game/keys.h"
#include "render/world_view.h"
#include "ui/ui_config.h"

namespace br {

void runCoreDataTests(Content& content, std::uint32_t simSeed,
                      CoreTestRunner& runner) {
    // 1. JSON: кириллица и суррогатная пара через \uXXXX.
    {
        json::Value root;
        std::string err;
        const std::string text =
            "{\"s\":\"\\u041f\\u0440\\u0438\\u0432\\u0435\\u0442 "
            "\\uD83D\\uDE00\"}";
        const bool parsed = json::parse(text, root, err);
        const json::Value* s = parsed ? root.find("s") : nullptr;
        const std::string value = s ? s->asString() : std::string();
        runner.check("JSON: разбор \\uXXXX", parsed);
        runner.check("JSON: кириллица + emoji", value == "Привет 😀");
    }

    // 1б. JSON: управляющие символы не должны теряться при dump.
    {
        json::Value root;
        std::string err;
        const bool parsed = json::parse("{\"s\":\"a\\b\\f\\u0001\"}", root, err);
        const json::Value* s = parsed ? root.find("s") : nullptr;
        const std::string value = s ? s->asString() : std::string();
        runner.check("JSON: \\b и \\f разобраны",
              parsed && value == std::string("a\b\f\1"));
        const std::string dumped = parsed ? json::dump(root) : std::string();
        runner.check("JSON: \\b и \\f сохранены",
              dumped.find("\\b") != std::string::npos &&
                  dumped.find("\\f") != std::string::npos &&
                  dumped.find("\\u0001") != std::string::npos);
    }

    // 1в. Строгие числа и asInt без UB.
    {
        json::Value root;
        std::string err;
        runner.check("JSON: ведущий + отклонён", !json::parse("{\"n\":+1}", root, err));
        runner.check("JSON: 1. отклонено", !json::parse("{\"n\":1.}", root, err));
        runner.check("JSON: 1e отклонено", !json::parse("{\"n\":1e}", root, err));
        runner.check("JSON: 1e300 разобран", json::parse("{\"n\":1e300}", root, err));
        const json::Value* n = root.find("n");
        runner.check("JSON: asInt не переполняет int", n && n->asInt(7) == 7);
    }

    // 1г. Файл с кириллицей в имени открывается по UTF-8.
    {
        const std::string path = testTempPath("core_test_кириллица.json");
        TempPathGuard tempGuard1(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text = "{\"ok\":1}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        json::Value v;
        std::string err;
        const bool ok = json::parseFile(path, v, err);
        runner.check("UTF-8 путь: файл открыт", ok);
        std::filesystem::remove(utf8Path(path));
    }

    // 1д. Строгие ключи меню и лимит 6 слотов.
    {
        int value = 0;
        runner.check("меню: ключ-число разобран", parseStrictNonNegInt("26", value) &&
                                                value == 26);
        runner.check("меню: текстовый ключ отклонён",
              !parseStrictNonNegInt("comment", value));
        json::Value arr;
        std::string err;
        const std::string seven = "[null,null,null,null,null,null,null]";
        json::parse(seven, arr, err);
        std::vector<MenuAction> actions;
        runner.check("меню: 7 кнопок отклонены",
              !parseMenuActions(arr, actions, err));
        json::parse("[{\"name\":\"Атака\"}]", arr, err);
        runner.check("меню: кнопка без kind отклонена",
              !parseMenuActions(arr, actions, err));
    }

    // 1д2. unit_menu: пустой types, pages-массив и запас типов для модов.
    {
        auto writeFile = [](const std::string& path, const std::string& text) {
            std::FILE* f = openFileUtf8(path, "wb");
            if (!f) return false;
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
            return true;
        };
        const std::string p1 = testTempPath("core_test_unit_empty.json");
        TempPathGuard tempGuard2(p1, false);
        writeFile(p1, "{\"types\":{}}");
        runner.check("unit_menu: пустой types отклонён",
              !loadUnitMenu(p1).has_value());
        std::filesystem::remove(utf8Path(p1));

        const std::string p2 = testTempPath("core_test_unit_pages.json");
        TempPathGuard tempGuard3(p2, false);
        writeFile(p2, "{\"types\":{\"0\":{\"pages\":[]}}}");
        runner.check("unit_menu: pages-массив отклонён",
              !loadUnitMenu(p2).has_value());
        std::filesystem::remove(utf8Path(p2));

        const std::string p3 = testTempPath("core_test_unit_mod.json");
        TempPathGuard tempGuard4(p3, false);
        writeFile(p3, "{\"types\":{\"63\":{\"main\":[]}}}");
        auto modMenu = loadUnitMenu(p3);
        runner.check("unit_menu: тип 63 доступен модам",
              modMenu && modMenu->byType.count(63) == 1);
        std::filesystem::remove(utf8Path(p3));

        const std::string p4 = testTempPath("core_test_building_empty.json");
        TempPathGuard tempGuard5(p4, false);
        writeFile(p4, "{\"buildings\":{}}");
        runner.check("building_menu: пустой buildings отклонён",
              !loadBuildingMenus(p4).has_value());
        std::filesystem::remove(utf8Path(p4));

        const std::string p5 = testTempPath("core_test_building_limit.json");
        TempPathGuard tempGuard6(p5, false);
        writeFile(p5,
                  "{\"buildings\":{\"hut\":[null,null,null,null,null,null,"
                  "null]}}");
        runner.check("building_menu: 7 кнопок отклонены",
              !loadBuildingMenus(p5).has_value());
        std::filesystem::remove(utf8Path(p5));
    }

    // 1д3. Мод может добавить только файл миссии, не подменяя весь data/.
    {
        const std::string modsDir = testTempPath("core_test_mods");
        TempPathGuard tempGuard7(modsDir, true);
        const std::string missionDir = modsDir + "/testmod/data/missions";
        std::error_code ec;
        std::filesystem::create_directories(
            utf8Path(missionDir), ec);
        const std::string missionPath = missionDir + "/w101_s4.json";
        std::FILE* mf = openFileUtf8(missionPath, "wb");
        if (mf) {
            const std::string text =
                "{\"id\":\"w101_s4\",\"name\":\"MOD MISSION\",\"human\":0}";
            std::fwrite(text.data(), 1, text.size(), mf);
            std::fclose(mf);
        }

        json::Value manifest;
        std::string err;
        const bool parsed =
            json::parseFile("assets/manifest.json", manifest, err);
        if (parsed) {
            for (auto& kv : manifest.obj) {
                if (kv.first == "mods_dir") {
                    kv.second.type = json::Value::Type::String;
                    kv.second.str = modsDir;
                }
                if (kv.first == "mods") {
                    kv.second.type = json::Value::Type::Array;
                    kv.second.arr.clear();
                    json::Value id;
                    id.type = json::Value::Type::String;
                    id.str = "testmod";
                    kv.second.arr.push_back(std::move(id));
                }
            }
        }
        const std::string manifestPath =
            testTempPath("core_test_manifest_mod.json");
        TempPathGuard tempGuard8(manifestPath, false);
        std::FILE* cf = openFileUtf8(manifestPath, "wb");
        if (cf) {
            const std::string text = json::dump(manifest);
            std::fwrite(text.data(), 1, text.size(), cf);
            std::fclose(cf);
        }

        Content modContent;
        bool contentOk = false;
        if (parsed) {
            auto cr = loadContent(manifestPath,
                                  "assets/data/maps/w101_s4.brmap");
            if (cr) {
                modContent = std::move(*cr);
                contentOk = true;
            }
        }
        runner.check("content: миссия из мода найдена", contentOk);
        runner.check("content: имя миссии из мода",
              modContent.mission.name == "MOD MISSION");

        std::filesystem::remove(utf8Path(manifestPath), ec);
        std::filesystem::remove_all(utf8Path(modsDir), ec);
    }

    // 1е. Манифест не пропускает path traversal.
    {
        const std::string path = testTempPath("core_test_manifest.json");
        TempPathGuard tempGuard9(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"root\":\"assets\",\"paths\":{\"bad\":\"../secret\"}}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        AssetManifest m;
        runner.check("манифест: ../ отклонён", !loadManifest(path).has_value());
        std::filesystem::remove(utf8Path(path));
    }

    // 1ж. jsonString не путает значение с именем другого ключа.
    {
        const std::string text = "{\"name\":\"id\",\"id\":\"value\"}";
        runner.check("map: jsonString по ключу, не по подстроке",
              jsonString(text, "id") == "value");
    }

    // 1з. Осиротевший маркер 123..127 без центра здания — чистый грунт.
    {
        MapData m;
        m.width = 64;
        m.height = 64;
        m.tiles.assign(64 * 64, 1);
        m.tiles[std::size_t(8) * 64 + 12] = 112;   // центр 2x2
        m.tiles[std::size_t(9) * 64 + 11] = 127;   // маркер 3x3-каймы
        runner.check("map: осиротевшая кайма 127 -> грунт 1",
              resolveTile(m, 11, 9) == 1);
    }

    // 1и. Одиночная клетка леса получает цельный тайл 384.
    {
        MapData m;
        m.width = 8;
        m.height = 8;
        m.tiles.assign(8 * 8, 1);
        m.tiles[std::size_t(3) * 8 + 3] = 61;
        runner.check("лес: одиночный тайл -> 384", resolveTile(m, 3, 3) == 384);
        m.tiles[std::size_t(3) * 8 + 4] = 62;
        runner.check("лес: тайл с соседом остаётся 61",
              resolveTile(m, 3, 3) == 61);
        m.tiles[std::size_t(3) * 8 + 4] = 1;
        m.tilesetJson = "{\"id\":\"w3land\"}";
        runner.check("лес: W3 без отдельного спрайта не подменяется",
              resolveTile(m, 3, 3) == 61);
    }

    // 1к. Четыре фазы воды: 56..60 — базовая, затем 113..127.
    {
        runner.check("вода: фаза 0 — базовый тайл",
              terrainAnimatedTile(56, 0) == 56);
        runner.check("вода: фаза 1", terrainAnimatedTile(56, 1) == 113);
        runner.check("вода: фаза 2", terrainAnimatedTile(60, 2) == 122);
        runner.check("вода: фаза 3", terrainAnimatedTile(60, 3) == 127);
        runner.check("вода: фаза 4 снова базовая",
              terrainAnimatedTile(56, 4) == 56);
    }

    // 1к2. Общая таблица анимаций: вода 56..60 и миллисекундный отсчёт.
    {
        auto animations = loadTileAnimations("assets/data/tile_animations.json");
        runner.check("анимации тайлов: файл загружен", animations.has_value());
        if (animations) {
            runner.check("анимации тайлов: вода 56..60 во всех наборах",
                         animations->find("w1land", 56) &&
                             animations->find("w2land", 60) &&
                             animations->find("w3land", 59) &&
                             animations->find("w4land", 57));
            runner.check("анимации тайлов: кадр 0 — база",
                         animations->frameFor("w1land", 56, 0) == 56);
            runner.check("анимации тайлов: 200 мс — кадр 1",
                         animations->frameFor("w1land", 56, 200) == 113);
            runner.check("анимации тайлов: 600 мс — кадр 3",
                         animations->frameFor("w1land", 60, 600) == 127);
            runner.check("анимации тайлов: 800 мс — снова база",
                         animations->frameFor("w1land", 56, 800) == 56);
            runner.check("анимации тайлов: 113 — кадр, не база",
                         animations->isAnimationFrame("w1land", 113) &&
                             !animations->isAnimationFrame("w1land", 56));
            runner.check("анимации тайлов: нет анимации — исходный тайл",
                         animations->frameFor("w1land", 1, 400) == 1);
        }
    }

    // 1к3. Точечный override типа и палитры в terrain.json.
    {
        const std::string path = testTempPath("core_test_terrain_overrides.json");
        TempPathGuard tempGuardTerrain(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"ranges\":[{\"from\":0,\"to\":0,\"kind\":\"border\","
                "\"name\":\"граница\",\"passable\":false}],"
                "\"default_passable\":false,"
                "\"overrides\":[{\"tile\":385,\"kind\":\"water\","
                "\"name\":\"тестовая вода\",\"ink\":\"#000060\","
                "\"paper\":\"#0000CD\",\"passable\":true,"
                "\"palette\":true,\"palette_group\":\"Тест\"}]}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        auto terrain = loadTerrain(path);
        runner.check("terrain overrides: файл загружен", terrain.has_value());
        if (terrain) {
            const TerrainRange* range = terrainFor(*terrain, 385);
            runner.check("terrain overrides: тип 385 — вода",
                         range && range->kind == "water" &&
                             range->hasPalette && range->palette &&
                             range->paletteGroup == "Тест");
            runner.check("terrain overrides: passable override применён",
                         tilePassable(*terrain, 385) &&
                             !tilePassable(*terrain, 0));
        }
        std::filesystem::remove(utf8Path(path));
    }

    // 1к. dumpMission экранирует кавычки и не теряет поля.
    {
        Mission m;
        m.id = "m1";
        m.name = "Миссия \"кавычки\"";
        m.briefing = "строка\nвторая";
        m.zones.push_back(Zone{1, "зона", 2, 3, 4, 5, 0});
        const std::string text = dumpMission(m);
        const std::string path = testTempPath("core_test_mission.json");
        TempPathGuard tempGuardMission(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        Mission loaded;
        const auto missionR = loadMission(path);
        const bool missionOk = missionR.has_value();
        if (missionOk) loaded = *missionR;
        runner.check("mission: dump/load без ошибок", missionOk);
        runner.check("mission: кавычки сохранены", loaded.name == m.name);
        runner.check("mission: перевод строки сохранён", loaded.briefing == m.briefing);
        std::filesystem::remove(utf8Path(path));
    }

    // 1л. Отрицательная стоимость не проходит canAfford.
    {
        const int money = content.resources.moneyIndex;
        const std::pair<int, int> bad[1] = {{money, -1}};
        ResourcePool pool(content.resources, 2);
        runner.check("ресурсы: отрицательная цена отклонена",
              pool.canAfford(0, bad) == SpendResult::BadKind);
    }

    // 1м. MASTER=1: владельцы абсолютные, h*/k* не меняются местами.
    {
        auto docR = data::loadLevelJson(
            "assets/levels/level_kung_08.json");
        MapData km;
        LevelFile klf;
        if (docR) {
            km = std::move(docR->map);
            klf = std::move(docR->meta);
        }
        runner.check("level_json: кунг-уровень загружен", docR.has_value());
        runner.check("level_json: MASTER=1", klf.master == br::Side::Kung);
        bool hasKungUnit = false;
        bool hasHumanUnit = false;
        for (const UnitRecord& u : km.units) {
            if (u.owner == 0) hasHumanUnit = true;
            if (u.owner == 1) hasKungUnit = true;
        }
        runner.check("level_json: стороны юнитов не инвертированы",
              hasKungUnit && hasHumanUnit);
        json::Value lj;
        std::string jerr;
        const bool ljParsed = json::parse(km.levelJson, lj, jerr);
        const json::Value* ljSides = ljParsed ? lj.find("sides") : nullptr;
        runner.check("level_json: hARC/kARC не переставлены",
              ljSides &&
                  ljSides->find("hARC")->asInt(-1) == 0 &&
                  ljSides->find("kARC")->asInt(-1) == 2);
    }

    // 3. Обзор юнита = sight + 2.
    {
        bool visionOk = true;
        for (const UnitStats& u : content.rules.units) {
            if (u.vision != u.sight + 2) {
                visionOk = false;
                std::printf("  юнит %d: vision %d != sight %d + 2\n", u.id,
                            u.vision, u.sight);
            }
        }
        runner.check("обзор: vision = sight + 2", visionOk);
    }

    // 3б. Якорь рамок зданий: центр рамки лежит в её углу/середине.
    {
        auto framesR = loadBuildingFrames(
            "assets/data/building_frames.json", "w1land");
        BuildingFrames frames;
        if (framesR) frames = std::move(*framesR);
        bool anchorOk = framesR.has_value();
        int checked = 0;
        for (std::size_t tile = 0; tile < frames.byTile.size(); ++tile) {
            const BuildingFrame& f = frames.byTile[tile];
            if (f.size == 0) continue;
            ++checked;
            const int centerIndex = (f.size == 2) ? 3 : 4;
            if (f.tiles[std::size_t(centerIndex)] != int(tile)) {
                anchorOk = false;
                std::printf("  рамка %zu: центр не в слоте %d\n", tile,
                            centerIndex);
            }
        }
        runner.check("рамки зданий: загружены", framesR.has_value());
        runner.check("рамки зданий: якорь 2x2/3x3", anchorOk && checked > 0);
    }

    // 3в. Данные аудита: крупные спрайты, цена леса, трупы, заклинания.
    {
        const UnitSprite* big = content.catalog.byId(24);
        runner.check("юниты: существо 3x2 считается крупным", big && big->big);
        const UnitStats* archer = content.rules.unit(3);
        runner.check("правила: у лучника цена в лесе", archer && archer->hireWood == 50);
        runner.check("правила: лучник стоит 450 и требует лесопилку",
              archer && archer->hireCost == 450 &&
                  !archer->requiredBuildings.empty() &&
                  archer->requiredBuildings.front() == "sawmill");
        const UnitStats* worker = content.rules.unit(0);
        runner.check("правила: рабочий стоит 400", worker && worker->hireCost == 400);
        const UnitStats* carried = content.rules.unit(1);
        runner.check("правила: у варианта с грузом нет цены найма",
              carried && carried->hireCost == 0);
        runner.check("правила: каденция лучника 7", archer && archer->attackTicks == 7);
        runner.check("трупы: таблица покрывает 27 типов",
              content.corpses.typeToView.size() >= 27);
        const SpellDef* rain = content.spells.find(11);
        runner.check("заклинания: дождь из 4 капель",
              rain && rain->dropCount == 4);
    }

    // 3в2. buildings.json приведён к мастер-документу.
    {
        const BuildingInfo* smith = content.rules.building(4);
        const BuildingInfo* tower = content.rules.building(6);
        const BuildingInfo* palace = content.rules.building(7);
        const BuildingInfo* main = content.rules.building(0);
        const BuildingInfo* fort = content.rules.building(1);
        const BuildingInfo* fortK = content.rules.building(11);
        const BuildingInfo* kMain = content.rules.building(10);
        const BuildingInfo* shack = content.rules.building(18);
        runner.check("здания: иконка кузни 30", smith && smith->icon == 30);
        runner.check("здания: иконка башни 32", tower && tower->icon == 32);
        runner.check("здания: иконка дворца 33", palace && palace->icon == 33);
        runner.check("здания: главная нанимает только рабочего",
              main && main->produces.size() == 1 && main->produces[0] == 0);
        runner.check("здания: форт — воин/лучник/конник/катапульта",
              fort && fort->produces ==
                          std::vector<int>({4, 3, 8, 7}));
        runner.check("здания: форт кунгов — тот же порядок",
              fortK && fortK->produces ==
                           std::vector<int>({13, 12, 17, 16}));
        runner.check("здания: иконки кунгов 35..43",
              kMain && kMain->icon == 35 && fortK && fortK->icon == 36 &&
                  shack && shack->icon == 43);
        runner.check("здания: имена кунгов",
              kMain && kMain->name == "Дом Воеводы" &&
                  fortK && fortK->name == "Крепость" &&
                  shack && shack->name == "Амбар");
        runner.check("здания: цены церкви/кузни/конюшни/башни",
              content.rules.building(3)->costMoney == 800 &&
                  content.rules.building(3)->costWood == 500 &&
                  content.rules.building(4)->costMoney == 900 &&
                  content.rules.building(4)->costWood == 400 &&
                  content.rules.building(5)->costMoney == 1000 &&
                  content.rules.building(5)->costWood == 400 &&
                  content.rules.building(6)->costMoney == 1400 &&
                  content.rules.building(6)->costWood == 300);
        bool visionOk = true;
        for (const BuildingInfo& b : content.rules.buildings)
            if (b.vision != 3) visionOk = false;
        runner.check("здания: единый обзор 3", visionOk);
    }

    // 3в3. Горение: только здание игрока и только при DIFFIC == 1.
    {
        runner.check("экономика: рубка 240 тиков",
              content.resources.chopTicks == 240);
        SimState fire = initSim(content, simSeed);
        int playerBldId = -1;
        int enemyBldId = -1;
        int playerMaxHp = 0;
        int enemyMaxHp = 0;
        for (BuildingState& b : fire.buildings) {
            const BuildingInfo* info = content.rules.building(b.type);
            if (!b.alive || !info || info->key == "mine") continue;
            if (b.owner == content.mission.human && playerBldId < 0) {
                b.hp = info->health / 2;
                playerMaxHp = info->health;
                playerBldId = b.id;
            } else if (b.owner != content.mission.human && enemyBldId < 0) {
                b.hp = info->health / 2;
                enemyMaxHp = info->health;
                enemyBldId = b.id;
            }
        }
        runner.check("горение: есть здание игрока", playerBldId >= 0);
        if (playerBldId >= 0) {
            fire.aiDifficult = 0;
            for (int i = 0; i < 16; ++i) stepSim(fire, content);
            for (const BuildingState& b : fire.buildings)
                if (b.id == playerBldId)
                    runner.check("горение: при DIFFIC=0 HP игрока не падает",
                          b.hp == playerMaxHp / 2);

            fire.aiDifficult = 1;
            for (int i = 0; i < 16; ++i) stepSim(fire, content);
            for (const BuildingState& b : fire.buildings) {
                if (b.id == playerBldId)
                    runner.check("горение: при DIFFIC=1 HP игрока падает",
                          b.hp < playerMaxHp / 2);
                if (b.id == enemyBldId)
                    runner.check("горение: при DIFFIC=1 здание ИИ не горит",
                          b.hp == enemyMaxHp / 2);
            }
        }
    }

    // 3в4. Ремонт: рабочий восстанавливает повреждённое здание.
    {
        SimState sim = initSim(content, simSeed);
        const int side = content.mission.human;
        int workerId = -1;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == side) {
                const UnitSprite* sp = content.catalog.byId(u.type);
                if (sp && sp->role == "worker") {
                    workerId = u.id;
                    break;
                }
            }
        int buildingId = -1;
        int beforeHp = 0;
        int bldCx = -1;
        int bldCy = -1;
        for (BuildingState& b : sim.buildings) {
            const BuildingInfo* info = content.rules.building(b.type);
            if (!b.alive || b.owner != side || !info || info->key == "mine")
                continue;
            b.hp = info->health / 2;
            beforeHp = b.hp;
            buildingId = b.id;
            bldCx = b.cx;
            bldCy = b.cy;
            break;
        }
        runner.check("ремонт: есть рабочий и здание",
              workerId >= 0 && buildingId >= 0);
        if (workerId >= 0 && buildingId >= 0) {
            const int money = content.resources.moneyIndex;
            const int wood = content.resources.woodIndex;
            sim.pools[std::size_t(side)].add(side, money, 1000);
            sim.pools[std::size_t(side)].add(side, wood, 1000);
            std::string why;
            int hitCx = -1;
            int hitCy = -1;
            const bool centerHit = buildingCenterAt(content.map, bldCx, bldCy,
                                                    &hitCx, &hitCy);
            runner.check("ремонт: клик по центру здания",
                  centerHit && hitCx == bldCx && hitCy == bldCy);
            runner.check("ремонт: приказ принят",
                  orderRepair(sim, content, workerId, buildingId, &why));
            for (int i = 0; i < 240; ++i) stepSim(sim, content);
            for (const BuildingState& b : sim.buildings)
                if (b.id == buildingId)
                    runner.check("ремонт: HP вырос", b.hp > beforeHp);
        }
    }

    // 3г. Стартовые уровни не являются потолком исследований.
    {
        runner.check("правила: archer max = 2",
              researchLimit(content.limits, 0, "archer") == 2);
        runner.check("правила: blade max = 2",
              researchLimit(content.limits, 0, "blade") == 2);
        runner.check("правила: horse max = 3",
              researchLimit(content.limits, 0, "horse") == 3);
        const auto badR = loadLevelLimits("");
        runner.check("LEVEL: пустая секция — ошибка", !badR.has_value());

        const auto wallR = loadLevelLimits(
            "{\"sides\":{\"hWALL\":17,\"kWALL\":17}}");
        runner.check("LEVEL: hWALL=17 читается как флаг",
              wallR && (*wallR).sides[0].wall == 1 &&
                  (*wallR).sides[1].wall == 1);
        const auto badFirst = loadLevelLimits(
            "{\"sides\":{\"lev1ST\":1000001}}");
        const auto badDelay = loadLevelLimits(
            "{\"sides\":{\"levDEL\":1000001}}");
        const auto badMax = loadLevelLimits(
            "{\"sides\":{\"levMAX\":257}}");
        runner.check("LEVEL: переполняющие таймеры/размер волны отвергаются",
                     !badFirst.has_value() && !badDelay.has_value() &&
                         !badMax.has_value());
    }

    // Заклинание с нулевой ценой лечения раньше делило на ноль.
    {
        std::ifstream in("assets/data/spells.json", std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        std::string text = ss.str();
        const std::string needle = "\"heal_cost_per_hp\": 2";
        const std::size_t pos = text.find(needle);
        if (pos != std::string::npos)
            text.replace(pos, needle.size(), "\"heal_cost_per_hp\": 0");
        const std::string tmp =
            testTempPath("core_test_bad_spell_heal.json");
        {
            std::ofstream out(tmp, std::ios::binary);
            out << text;
        }
        auto r = loadSpells(tmp);
        runner.check("заклинания: heal_cost_per_hp=0 отвергается",
                     pos != std::string::npos && !r.has_value());
    }

    // 3д. TileRects: null допустим, битые/отрицательные — ошибка.
    {
        const std::string path = testTempPath("core_test_rects.json");
        TempPathGuard tempGuard10(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"sets\":{\"w1land\":{\"rects\":"
                "[[0,0,16,16],null,[-1,0,16,16]]}}}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        runner.check("tile_rects: отрицательный rect отклонён",
              !loadTileRects(path, "w1land").has_value());
        std::filesystem::remove(utf8Path(path));
    }

    // 3е. boss_patch — отдельное условие конца, а не Standard.
    {
        runner.check("mission: boss_patch распознан",
              parseEndCondition("boss_patch") == EndCondition::BossPatch);
        runner.check("mission: имя boss_patch",
              std::string(endConditionName(EndCondition::BossPatch)) ==
                  "boss_patch");
    }

    // 4. Развитие не упирается в жёсткий лимит 3.
    {
        const int limit = researchLimit(content.limits, 0, "development");
        runner.check("развитие: лимит не меньше 4", limit >= 4);
    }

    // 6. Меню рабочих кунгов и иконка башни.
    {
        const auto kung = content.unitMenu.byType.find(9);
        runner.check("меню: рабочий кунгов есть", kung != content.unitMenu.byType.end());
        if (kung != content.unitMenu.byType.end()) {
            const auto& pages = kung->second.pages;
            runner.check("меню кунгов: page 4 — амбар",
                  pages.count(4) && pages.at(4).size() > 0 &&
                      pages.at(4)[0].key == "shack");
            runner.check("меню кунгов: page 5 — светлица",
                  pages.count(5) && pages.at(5).size() > 0 &&
                      pages.at(5)[0].key == "shrine");
        }
        const auto human = content.unitMenu.byType.find(0);
        if (human != content.unitMenu.byType.end()) {
            const auto& p5 = human->second.pages;
            bool tower32 = false;
            if (p5.count(5))
                for (const MenuAction& a : p5.at(5))
                    if (a.key == "tower" && a.icon == 32) tower32 = true;
            runner.check("меню: иконка башни 32", tower32);
        }
        const auto priest = content.unitMenu.byType.find(5);
        const auto wizard = content.unitMenu.byType.find(6);
        const auto necro = content.unitMenu.byType.find(14);
        const auto warlock = content.unitMenu.byType.find(15);
        runner.check("меню магов: ровно 6 слотов",
              priest != content.unitMenu.byType.end() &&
                  priest->second.main.size() == 6 &&
                  wizard != content.unitMenu.byType.end() &&
                  wizard->second.main.size() == 6 &&
                  necro != content.unitMenu.byType.end() &&
                  necro->second.main.size() == 6 &&
                  warlock != content.unitMenu.byType.end() &&
                  warlock->second.main.size() == 6);
        auto spellArgs = [](const UnitMenuDef& def) {
            std::vector<int> args;
            for (const MenuAction& a : def.main)
                if (a.kind == "spell") args.push_back(a.arg);
            return args;
        };
        runner.check("меню магов: заклинания по классам",
              priest != content.unitMenu.byType.end() &&
                  spellArgs(priest->second) ==
                      std::vector<int>({16, 17, 18}) &&
                  wizard != content.unitMenu.byType.end() &&
                  spellArgs(wizard->second) ==
                      std::vector<int>({10, 11, 12}) &&
                  necro != content.unitMenu.byType.end() &&
                  spellArgs(necro->second) ==
                      std::vector<int>({19, 20, 21}) &&
                  warlock != content.unitMenu.byType.end() &&
                  spellArgs(warlock->second) ==
                      std::vector<int>({13, 14, 15}));
    }

    // 40. Регрессия: чтение секции panel.queue_badge из ui.json.
    {
        const std::string path = testTempPath("core_test_ui_badge.json");
        TempPathGuard tempGuard11(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"panel\":{\"queue_badge\":{\"scale\":3,\"offset_x\":7,"
                "\"offset_y\":9,\"align\":\"top_right\"}}}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        UiConfig cfg;
        const bool defaultOk =
            cfg.panel.queueBadge.scale == 2 &&
            cfg.panel.queueBadge.offsetX == 5 &&
            cfg.panel.queueBadge.offsetY == 5 &&
            cfg.panel.queueBadge.align == "bottom_left";
        const std::string err = loadUi(path, cfg);
        const bool loadedOk =
            err.empty() &&
            cfg.panel.queueBadge.scale == 3 &&
            cfg.panel.queueBadge.offsetX == 7 &&
            cfg.panel.queueBadge.offsetY == 9 &&
            cfg.panel.queueBadge.align == "top_right";
        runner.check("ui_config: параметры panel.queue_badge читаются из JSON",
              defaultOk && loadedOk);
        std::filesystem::remove(utf8Path(path));
    }

    // 40б. Регрессия: секция screens и разрешение путей UiScreens.
    {
        const std::string path = testTempPath("core_test_ui_screens.json");
        TempPathGuard tempGuard12(path, false);
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"screens\":{"
                "\"dir\":\"custom/screens/\","
                "\"startup\":[{\"image\":\"INTRO.png\",\"duration_ms\":1500},"
                "\"LOGO.png\"],"
                "\"defeat\":\"LOSE.png\","
                "\"victory_human\":\"WIN_H.png\","
                "\"victory_kung\":\"WIN_K.png\","
                "\"briefing_human\":[\"H1.png\",\"H2.png\"],"
                "\"briefing_kung\":[\"K1.png\"]"
                "}}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        UiConfig cfg;
        const std::string err = loadUi(path, cfg);
        const bool loadedOk =
            err.empty() && cfg.screens.dir == "custom/screens/" &&
            cfg.screens.startup.size() == 2 &&
            cfg.screens.startup[0].image == "INTRO.png" &&
            cfg.screens.startup[0].durationMs == 1500 &&
            cfg.screens.startup[1].image == "LOGO.png" &&
            cfg.screens.startup[1].durationMs == 2400 &&
            cfg.screens.defeat == "LOSE.png" &&
            cfg.screens.victoryHuman == "WIN_H.png" &&
            cfg.screens.victoryKung == "WIN_K.png" &&
            cfg.screens.resolve("INTRO.png") == "custom/screens/INTRO.png" &&
            cfg.screens.resolve("assets/art/OTHER.png") ==
                "assets/art/OTHER.png" &&
            cfg.screens.briefingHuman.size() == 2 &&
            cfg.screens.briefingKung.size() == 1;
        runner.check("ui_config: секция screens и resolve работают корректно",
              loadedOk);
        std::filesystem::remove(utf8Path(path));
    }

    // 49. O(1)-индексы каталога юнитов и правил.
    {
        bool rulesOk = !content.rules.units.empty();
        for (std::size_t i = 0; i < content.rules.units.size(); ++i) {
            const UnitStats& u = content.rules.units[i];
            if (content.rules.unit(u.id) != &u) rulesOk = false;
        }
        bool catalogOk = !content.catalog.units.empty();
        for (std::size_t i = 0; i < content.catalog.units.size(); ++i) {
            const UnitSprite& u = content.catalog.units[i];
            if (content.catalog.byId(u.id) != &u) catalogOk = false;
        }
        bool buildingsOk = !content.rules.buildings.empty();
        for (std::size_t i = 0; i < content.rules.buildings.size(); ++i) {
            const BuildingInfo& b = content.rules.buildings[i];
            if (content.rules.building(b.id) != &b) buildingsOk = false;
        }
        runner.check("каталог: O(1)-поиск unit/byId возвращает исходные записи",
              rulesOk && catalogOk && buildingsOk &&
                  content.rules.unit(-1) == nullptr &&
                  content.catalog.byId(-1) == nullptr &&
                  content.rules.building(-1) == nullptr &&
                  content.rules.building(9999) == nullptr);
    }

    // 51. Моды через AssetManifest: путь уровня и keys.json.
    {
        const std::string modsDir = testTempPath("core_test_manifest_mods");
        TempPathGuard tempGuard13(modsDir, true);
        const std::string modRoot = modsDir + "/mymod";
        const std::string modLevels = modRoot + "/levels";
        const std::string modData = modRoot + "/data";
        std::error_code ec;
        std::filesystem::create_directories(
            utf8Path(modLevels), ec);
        std::filesystem::create_directories(
            utf8Path(modData), ec);

        std::string base;
        if (std::FILE* lf =
                openFileUtf8("assets/levels/level_human_01.json", "rb")) {
            char buf[4096];
            std::size_t n = 0;
            while ((n = std::fread(buf, 1, sizeof buf, lf)) > 0)
                base.append(buf, n);
            std::fclose(lf);
        }
        auto writeText = [](const std::string& path,
                            const std::string& text) {
            std::FILE* f = openFileUtf8(path, "wb");
            if (!f) return false;
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
            return true;
        };
        const bool copied =
            !base.empty() &&
            writeText(modLevels + "/level_human_01.json", base);
        writeText(modData + "/keys.json",
                  "{\"bindings\":{\"stop\":[\"K\"]}}");

        AssetManifest m;
        m.root = "assets";
        m.modsDir = modsDir;
        m.mods = {"mymod"};
        const std::string resolved = data::levelPath(m, "human", 1);
        runner.check("моды: levelPath находит уровень в моде",
              copied &&
                  resolved == modLevels + "/level_human_01.json");

        std::vector<LevelFile> scanned;
        const std::string scanErr = data::scanLevels(m, scanned);
        bool foundHuman1 = false;
        for (const LevelFile& lf : scanned)
            if (lf.campaign == "human" && lf.number == 1)
                foundHuman1 = true;
        runner.check("моды: scanLevels читает уровни из мода",
              copied && scanErr.empty() && foundHuman1);

        const std::string keysPath =
            resolveRelativeAsset(m, "data/keys.json");
        KeyConfig kc = defaultKeys();
        std::vector<std::string> warns;
        const std::string kErr = loadKeys(keysPath, kc, &warns);
        runner.check("моды: keys.json из мода переопределил stop",
              keysPath == modData + "/keys.json" && kErr.empty() &&
                  kc.stop.matches(SDL_SCANCODE_K));
        std::filesystem::remove_all(utf8Path(modsDir), ec);
    }

    // «Охранять» вместо щита у боевых, щит первого уровня у созданий.
    {
        auto hasKind = [&](int type, const std::string& kind) {
            const auto it = content.unitMenu.byType.find(type);
            if (it == content.unitMenu.byType.end()) return false;
            for (const MenuAction& a : it->second.main)
                if (a.kind == kind) return true;
            return false;
        };
        auto guardAction = [&](int type) -> const MenuAction* {
            const auto it = content.unitMenu.byType.find(type);
            if (it == content.unitMenu.byType.end()) return nullptr;
            for (const MenuAction& a : it->second.main)
                if (a.kind == "guard") return &a;
            return nullptr;
        };
        const MenuAction* humanGuard = guardAction(3);
        const MenuAction* creatureGuard = guardAction(18);
        runner.check("меню: у лучника охрана со щитом по уровню",
                     humanGuard && humanGuard->iconBase == 4 &&
                         humanGuard->branch == "shield" &&
                         !hasKind(3, "shield"));
        runner.check("меню: у мага нет охраны",
                     hasKind(5, "hold") && !hasKind(5, "guard"));
        runner.check("меню: у создания охрана со щитом первого уровня",
                     creatureGuard && creatureGuard->icon == 4 &&
                         !hasKind(18, "shield"));
    }
}

}  // namespace br
