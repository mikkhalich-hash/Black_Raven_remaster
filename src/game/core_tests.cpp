// game/core_tests — аудит ядра.
#include "game/core_tests.h"

#include <cstdio>
#include <filesystem>
#include <string>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/building_menu.h"
#include "core/file_io.h"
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

int runCoreTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const std::string& what, bool ok) {
        std::printf("  %-56s %s\n", what.c_str(), ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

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
        check("JSON: разбор \\uXXXX", parsed);
        check("JSON: кириллица + emoji", value == "Привет 😀");
    }

    // 1б. JSON: управляющие символы не должны теряться при dump.
    {
        json::Value root;
        std::string err;
        const bool parsed = json::parse("{\"s\":\"a\\b\\f\\u0001\"}", root, err);
        const json::Value* s = parsed ? root.find("s") : nullptr;
        const std::string value = s ? s->asString() : std::string();
        check("JSON: \\b и \\f разобраны",
              parsed && value == std::string("a\b\f\1"));
        const std::string dumped = parsed ? json::dump(root) : std::string();
        check("JSON: \\b и \\f сохранены",
              dumped.find("\\b") != std::string::npos &&
                  dumped.find("\\f") != std::string::npos &&
                  dumped.find("\\u0001") != std::string::npos);
    }

    // 1в. Строгие числа и asInt без UB.
    {
        json::Value root;
        std::string err;
        check("JSON: ведущий + отклонён", !json::parse("{\"n\":+1}", root, err));
        check("JSON: 1. отклонено", !json::parse("{\"n\":1.}", root, err));
        check("JSON: 1e отклонено", !json::parse("{\"n\":1e}", root, err));
        check("JSON: 1e300 разобран", json::parse("{\"n\":1e300}", root, err));
        const json::Value* n = root.find("n");
        check("JSON: asInt не переполняет int", n && n->asInt(7) == 7);
    }

    // 1г. Файл с кириллицей в имени открывается по UTF-8.
    {
        const std::string path = "core_test_кириллица.json";
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text = "{\"ok\":1}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        json::Value v;
        std::string err;
        const bool ok = json::parseFile(path, v, err);
        check("UTF-8 путь: файл открыт", ok);
        std::filesystem::remove(std::filesystem::u8path(path));
    }

    // 1д. Строгие ключи меню и лимит 6 слотов.
    {
        int value = 0;
        check("меню: ключ-число разобран", parseStrictNonNegInt("26", value) &&
                                                value == 26);
        check("меню: текстовый ключ отклонён",
              !parseStrictNonNegInt("comment", value));
        json::Value arr;
        std::string err;
        const std::string seven = "[null,null,null,null,null,null,null]";
        json::parse(seven, arr, err);
        std::vector<MenuAction> actions;
        check("меню: 7 кнопок отклонены",
              !parseMenuActions(arr, actions, err));
        json::parse("[{\"name\":\"Атака\"}]", arr, err);
        check("меню: кнопка без kind отклонена",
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
        UnitMenu menu;
        const std::string p1 = "core_test_unit_empty.json";
        writeFile(p1, "{\"types\":{}}");
        check("unit_menu: пустой types отклонён",
              !loadUnitMenu(p1, menu).empty());
        std::filesystem::remove(std::filesystem::u8path(p1));

        const std::string p2 = "core_test_unit_pages.json";
        writeFile(p2, "{\"types\":{\"0\":{\"pages\":[]}}}");
        check("unit_menu: pages-массив отклонён",
              !loadUnitMenu(p2, menu).empty());
        std::filesystem::remove(std::filesystem::u8path(p2));

        const std::string p3 = "core_test_unit_mod.json";
        writeFile(p3, "{\"types\":{\"63\":{\"main\":[]}}}");
        check("unit_menu: тип 63 доступен модам",
              loadUnitMenu(p3, menu).empty() && menu.byType.count(63) == 1);
        std::filesystem::remove(std::filesystem::u8path(p3));

        BuildingMenus bm;
        const std::string p4 = "core_test_building_empty.json";
        writeFile(p4, "{\"buildings\":{}}");
        check("building_menu: пустой buildings отклонён",
              !loadBuildingMenus(p4, bm).empty());
        std::filesystem::remove(std::filesystem::u8path(p4));

        const std::string p5 = "core_test_building_limit.json";
        writeFile(p5,
                  "{\"buildings\":{\"hut\":[null,null,null,null,null,null,"
                  "null]}}");
        check("building_menu: 7 кнопок отклонены",
              !loadBuildingMenus(p5, bm).empty());
        std::filesystem::remove(std::filesystem::u8path(p5));
    }

    // 1д3. Мод может добавить только файл миссии, не подменяя весь data/.
    {
        const std::string modsDir = "core_test_mods";
        const std::string missionDir = modsDir + "/testmod/data/missions";
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::u8path(missionDir), ec);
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
        const std::string manifestPath = "core_test_manifest_mod.json";
        std::FILE* cf = openFileUtf8(manifestPath, "wb");
        if (cf) {
            const std::string text = json::dump(manifest);
            std::fwrite(text.data(), 1, text.size(), cf);
            std::fclose(cf);
        }

        Content modContent;
        const std::string loadErr =
            parsed ? loadContent(manifestPath,
                                 "assets/data/maps/w101_s4.brmap", modContent)
                   : "манифест не разобран";
        check("content: миссия из мода найдена", loadErr.empty());
        check("content: имя миссии из мода",
              modContent.mission.name == "MOD MISSION");

        std::filesystem::remove(std::filesystem::u8path(manifestPath), ec);
        std::filesystem::remove_all(std::filesystem::u8path(modsDir), ec);
    }

    // 1е. Манифест не пропускает path traversal.
    {
        const std::string path = "core_test_manifest.json";
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"root\":\"assets\",\"paths\":{\"bad\":\"../secret\"}}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        AssetManifest m;
        std::string err;
        check("манифест: ../ отклонён", !loadManifest(path, m).empty());
        std::filesystem::remove(std::filesystem::u8path(path));
    }

    // 1ж. jsonString не путает значение с именем другого ключа.
    {
        const std::string text = "{\"name\":\"id\",\"id\":\"value\"}";
        check("map: jsonString по ключу, не по подстроке",
              jsonString(text, "id") == "value");
    }

    // 1з. Маркер 123..127 у 2x2-здания не выходит за блок.
    {
        MapData m;
        m.width = 64;
        m.height = 64;
        m.tiles.assign(64 * 64, 1);
        m.tiles[std::size_t(8) * 64 + 12] = 112;   // центр 2x2
        m.tiles[std::size_t(9) * 64 + 11] = 127;   // маркер 3x3-каймы
        check("map: 2x2-маркер pos=7 не уходит в чужой блок",
              resolveTile(m, 11, 9) == 127);
    }

    // 1и. Четыре фазы воды: 56..60 — базовая, затем 113..127.
    {
        check("вода: фаза 0 — базовый тайл",
              terrainAnimatedTile(56, 0) == 56);
        check("вода: фаза 1", terrainAnimatedTile(56, 1) == 113);
        check("вода: фаза 2", terrainAnimatedTile(60, 2) == 122);
        check("вода: фаза 3", terrainAnimatedTile(60, 3) == 127);
        check("вода: фаза 4 снова базовая",
              terrainAnimatedTile(56, 4) == 56);
    }

    // 1к. dumpMission экранирует кавычки и не теряет поля.
    {
        Mission m;
        m.id = "m1";
        m.name = "Миссия \"кавычки\"";
        m.briefing = "строка\nвторая";
        m.zones.push_back(Zone{1, "зона", 2, 3, 4, 5, 0});
        const std::string text = dumpMission(m);        const std::string path = "core_test_mission.json";
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        Mission loaded;
        const std::string err = loadMission(path, loaded);
        check("mission: dump/load без ошибок", err.empty());
        check("mission: кавычки сохранены", loaded.name == m.name);
        check("mission: перевод строки сохранён", loaded.briefing == m.briefing);
        std::filesystem::remove(std::filesystem::u8path(path));
    }

    // 1л. Отрицательная стоимость не проходит canAfford.
    {
        const int money = content.resources.moneyIndex;
        const std::pair<int, int> bad[1] = {{money, -1}};
        ResourcePool pool(content.resources, 2);
        check("ресурсы: отрицательная цена отклонена",
              pool.canAfford(0, bad) == SpendResult::BadKind);
    }

    // 1м. MASTER=1: владельцы абсолютные, h*/k* не меняются местами.
    {
        MapData km;
        LevelFile klf;
        const std::string err =
            data::loadLevelJson("assets/levels/level_kung_08.json", km, klf);
        check("level_json: кунг-уровень загружен", err.empty());
        check("level_json: MASTER=1", klf.master == 1);
        bool hasKungUnit = false;
        bool hasHumanUnit = false;
        for (const UnitRecord& u : km.units) {
            if (u.owner == 0) hasHumanUnit = true;
            if (u.owner == 1) hasKungUnit = true;
        }
        check("level_json: стороны юнитов не инвертированы",
              hasKungUnit && hasHumanUnit);
        json::Value lj;
        std::string jerr;
        const bool ljParsed = json::parse(km.levelJson, lj, jerr);
        const json::Value* ljSides = ljParsed ? lj.find("sides") : nullptr;
        check("level_json: hARC/kARC не переставлены",
              ljSides &&
                  ljSides->find("hARC")->asInt(-1) == 0 &&
                  ljSides->find("kARC")->asInt(-1) == 2);
    }

    // 2. Строй не занимает клетку постороннего союзника.
    {
        SimState sim = initSim(content, simSeed);
        const int owner = content.mission.human;

        // Ищем две соседние свободные клетки без юнитов.
        int ax = -1;
        int ay = -1;
        int bx = -1;
        int by = -1;
        auto occupied = [&](int x, int y) {
            for (const UnitState& u : sim.units)
                if (u.alive && u.x / kCellUnits == x && u.y / kCellUnits == y)
                    return true;
            return false;
        };
        for (int y = 5; y < 40 && bx < 0; ++y)
            for (int x = 5; x < 40 && bx < 0; ++x) {
                if (!sim.grid.free(x, y) || occupied(x, y)) continue;
                if (!sim.grid.free(x + 1, y) || occupied(x + 1, y)) continue;
                ax = x;
                ay = y;
                bx = x + 1;
                by = y;
            }
        check("строй: нашлись две свободные клетки", bx >= 0);
        if (bx >= 0) {
            // A — член отряда на целевой клетке, B — посторонний союзник.
            int aId = -1;
            int bId = -1;
            for (const UnitState& u : sim.units) {
                if (!u.alive || u.owner != owner) continue;
                if (aId < 0) aId = u.id;
                else if (bId < 0) bId = u.id;
            }
            check("строй: есть два союзника", aId >= 0 && bId >= 0);
            for (UnitState& u : sim.units) {
                if (u.id == aId) {
                    u.x = ax * kCellUnits + kCellUnits / 2;
                    u.y = ay * kCellUnits + kCellUnits / 2;
                }
                if (u.id == bId) {
                    u.x = bx * kCellUnits + kCellUnits / 2;
                    u.y = by * kCellUnits + kCellUnits / 2;
                }
            }
            const std::vector<int> members{aId};
            const std::vector<int> cells =
                formationCells(sim, ax, ay, owner, 20, &members);
            const int target = sim.grid.pack(ax, ay);
            const int outsider = sim.grid.pack(bx, by);
            bool hasTarget = false;
            bool hasOutsider = false;
            for (int c : cells) {
                if (c == target) hasTarget = true;
                if (c == outsider) hasOutsider = true;
            }
            check("строй: клетка члена отряда доступна", hasTarget);
            check("строй: клетка постороннего союзника занята", !hasOutsider);
        }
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
        check("обзор: vision = sight + 2", visionOk);
    }

    // 3б. Якорь рамок зданий: центр рамки лежит в её углу/середине.
    {
        BuildingFrames frames;
        const std::string err =
            loadBuildingFrames("assets/data/building_frames.json", "w1land",
                               frames);
        bool anchorOk = err.empty();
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
        check("рамки зданий: загружены", err.empty());
        check("рамки зданий: якорь 2x2/3x3", anchorOk && checked > 0);
    }

    // 3в. Данные аудита: крупные спрайты, цена леса, трупы, заклинания.
    {
        const UnitSprite* big = content.catalog.byId(24);
        check("юниты: существо 3x2 считается крупным", big && big->big);
        const UnitStats* archer = content.rules.unit(3);
        check("правила: у лучника цена в лесе", archer && archer->hireWood == 50);
        check("правила: лучник стоит 450 и требует лесопилку",
              archer && archer->hireCost == 450 &&
                  !archer->requiredBuildings.empty() &&
                  archer->requiredBuildings.front() == "sawmill");
        const UnitStats* worker = content.rules.unit(0);
        check("правила: рабочий стоит 400", worker && worker->hireCost == 400);
        const UnitStats* carried = content.rules.unit(1);
        check("правила: у варианта с грузом нет цены найма",
              carried && carried->hireCost == 0);
        check("правила: каденция лучника 7", archer && archer->attackTicks == 7);
        check("трупы: таблица покрывает 27 типов",
              content.corpses.typeToView.size() >= 27);
        const SpellDef* rain = content.spells.find(11);
        check("заклинания: дождь из 4 капель",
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
        check("здания: иконка кузни 30", smith && smith->icon == 30);
        check("здания: иконка башни 32", tower && tower->icon == 32);
        check("здания: иконка дворца 33", palace && palace->icon == 33);
        check("здания: главная нанимает только рабочего",
              main && main->produces.size() == 1 && main->produces[0] == 0);
        check("здания: форт — воин/лучник/конник/катапульта",
              fort && fort->produces ==
                          std::vector<int>({4, 3, 8, 7}));
        check("здания: форт кунгов — тот же порядок",
              fortK && fortK->produces ==
                           std::vector<int>({13, 12, 17, 16}));
        check("здания: иконки кунгов 35..43",
              kMain && kMain->icon == 35 && fortK && fortK->icon == 36 &&
                  shack && shack->icon == 43);
        check("здания: имена кунгов",
              kMain && kMain->name == "Дом Воеводы" &&
                  fortK && fortK->name == "Крепость" &&
                  shack && shack->name == "Амбар");
        check("здания: цены церкви/кузни/конюшни/башни",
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
        check("здания: единый обзор 3", visionOk);
    }

    // 3в3. Горение: только здание игрока и только при DIFFIC == 1.
    {
        check("экономика: рубка 240 тиков",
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
        check("горение: есть здание игрока", playerBldId >= 0);
        if (playerBldId >= 0) {
            fire.aiDifficult = 0;
            for (int i = 0; i < 16; ++i) stepSim(fire, content);
            for (const BuildingState& b : fire.buildings)
                if (b.id == playerBldId)
                    check("горение: при DIFFIC=0 HP игрока не падает",
                          b.hp == playerMaxHp / 2);

            fire.aiDifficult = 1;
            for (int i = 0; i < 16; ++i) stepSim(fire, content);
            for (const BuildingState& b : fire.buildings) {
                if (b.id == playerBldId)
                    check("горение: при DIFFIC=1 HP игрока падает",
                          b.hp < playerMaxHp / 2);
                if (b.id == enemyBldId)
                    check("горение: при DIFFIC=1 здание ИИ не горит",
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
        check("ремонт: есть рабочий и здание",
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
            check("ремонт: клик по центру здания",
                  centerHit && hitCx == bldCx && hitCy == bldCy);
            check("ремонт: приказ принят",
                  orderRepair(sim, content, workerId, buildingId, &why));
            for (int i = 0; i < 240; ++i) stepSim(sim, content);
            for (const BuildingState& b : sim.buildings)
                if (b.id == buildingId)
                    check("ремонт: HP вырос", b.hp > beforeHp);
        }
    }

    // 3г. Стартовые уровни не являются потолком исследований.
    {
        check("правила: archer max = 2",
              researchLimit(content.limits, 0, "archer") == 2);
        check("правила: blade max = 2",
              researchLimit(content.limits, 0, "blade") == 2);
        check("правила: horse max = 3",
              researchLimit(content.limits, 0, "horse") == 3);
        LevelLimits bad;
        bad.valid = true;
        check("LEVEL: ошибка сбрасывает valid",
              !loadLevelLimits("", bad).empty() && !bad.valid);

        LevelLimits wall;
        const std::string err = loadLevelLimits(
            "{\"sides\":{\"hWALL\":17,\"kWALL\":17}}", wall);
        check("LEVEL: hWALL=17 читается как флаг",
              err.empty() && wall.sides[0].wall == 1 &&
                  wall.sides[1].wall == 1);
    }

    // 3д. TileRects: null допустим, битые/отрицательные — ошибка.
    {
        const std::string path = "core_test_rects.json";
        std::FILE* f = openFileUtf8(path, "wb");
        if (f) {
            const std::string text =
                "{\"sets\":{\"w1land\":{\"rects\":"
                "[[0,0,16,16],null,[-1,0,16,16]]}}}";
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
        TileRects rects;
        check("tile_rects: отрицательный rect отклонён",
              !loadTileRects(path, "w1land", rects).empty());
        std::filesystem::remove(std::filesystem::u8path(path));
    }

    // 3е. boss_patch — отдельное условие конца, а не Standard.
    {
        check("mission: boss_patch распознан",
              parseEndCondition("boss_patch") == EndCondition::BossPatch);
        check("mission: имя boss_patch",
              std::string(endConditionName(EndCondition::BossPatch)) ==
                  "boss_patch");
    }

    // 4. Развитие не упирается в жёсткий лимит 3.
    {
        const int limit = researchLimit(content.limits, 0, "development");
        check("развитие: лимит не меньше 4", limit >= 4);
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
        check("панель: есть занятое здание", buildingId >= 0);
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
            check("панель: ровно 6 слотов", cmds.size() == 6);
            check("панель: 6-й слот — отмена",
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
            check("панель: текущий заказ активен (queued=2, progress), прочие выключены",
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
            check("панель: при нехватке золота кнопка темнеет, но queued виден",
                  disabledWithBadge);
        }
    }

    // 6. Меню рабочих кунгов и иконка башни.
    {
        const auto kung = content.unitMenu.byType.find(9);
        check("меню: рабочий кунгов есть", kung != content.unitMenu.byType.end());
        if (kung != content.unitMenu.byType.end()) {
            const auto& pages = kung->second.pages;
            check("меню кунгов: page 4 — амбар",
                  pages.count(4) && pages.at(4).size() > 0 &&
                      pages.at(4)[0].key == "shack");
            check("меню кунгов: page 5 — светлица",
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
            check("меню: иконка башни 32", tower32);
        }
        const auto priest = content.unitMenu.byType.find(5);
        const auto wizard = content.unitMenu.byType.find(6);
        const auto necro = content.unitMenu.byType.find(14);
        const auto warlock = content.unitMenu.byType.find(15);
        check("меню магов: ровно 6 слотов",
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
        check("меню магов: заклинания по классам",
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
        check("лимиты: рабочий найден", worker >= 0);
        if (worker >= 0) {
            const int saved = gApp.cmdPage;
            gApp.cmdPage = 4;
            const auto p4 = buildCommands(sim, lim, {worker}, -1, 0);
            bool build4 = false;
            for (const CmdButton& b : p4) {
                if (b.kind != CmdKind::Build) continue;
                const BuildingInfo* bi = content.rules.building(b.arg);
                if (bi && (bi->key == "hut" || bi->key == "shack"))
                    build4 = true;
            }
            check("лимиты: maxB1=0 скрывает стройку", !build4);
            gApp.cmdPage = 5;
            const auto p5 = buildCommands(sim, lim, {worker}, -1, 0);
            bool build5 = false;
            for (const CmdButton& b : p5)
                if (b.kind == CmdKind::Build) build5 = true;
            check("лимиты: maxB2=0 скрывает стройку+", !build5);
            gApp.cmdPage = saved;
        }
    }

    // 8. HELPme и ZAMENA.
    {
        SimState sim = initSim(content, simSeed);
        sim.aiEnabled = 1;
        sim.playerSide = 0;
        UnitState* guard = nullptr;
        UnitState* recruit = nullptr;
        int attacker = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive) continue;
            if (u.owner == 0 && attacker < 0) attacker = u.id;
            if (u.owner == 1 && u.type == 13) {
                if (!guard) guard = &u;
                else if (!recruit) recruit = &u;
            }
        }
        check("ИИ: есть охранник, новобранец и цель",
              guard && recruit && attacker >= 0);
        if (guard && recruit && attacker >= 0) {
            guard->aiRole = AiRole::Guard;
            guard->homeX = 20;
            guard->homeY = 20;
            guard->x = 20 * kCellUnits;
            guard->y = 20 * kCellUnits;
            recruit->aiRole = AiRole::WaveRecruit;
            recruit->x = 40 * kCellUnits;
            recruit->y = 40 * kCellUnits;
            triggerHelpMe(sim, 1, 20, 20, attacker, 6);
            check("ИИ: охранник перешёл в атаку",
                  guard->aiRole == AiRole::Attacker &&
                      guard->targetId == attacker);
            check("ИИ: новобранец занял пост",
                  recruit->aiRole == AiRole::Guard &&
                      recruit->homeX == 20 && recruit->homeY == 20);
        }
    }

    // 10. Меню кунгов и магов: свои постройки, без дублей заклинаний.
    {
        SimState sim = initSim(content, simSeed);
        sim.research[1].development = 2;
        sim.research[1].cleric = 3;
        sim.research[1].wizard = 3;
        content.limits.valid = true;
        content.limits.sides[1].maxB1 = 2;
        content.limits.sides[1].maxB2 = 4;

        UnitState workerK;
        workerK.id = sim.nextUnitId++;
        workerK.type = 9;
        workerK.owner = 1;
        workerK.alive = true;
        sim.units.push_back(workerK);

        const int savedPage = gApp.cmdPage;
        gApp.cmdPage = 4;
        const std::vector<CmdButton> kBtns =
            buildCommands(sim, content, {workerK.id}, -1, 1);
        gApp.cmdPage = savedPage;

        bool hasShack = false;
        bool hasHumanHut = false;
        for (const CmdButton& b : kBtns) {
            if (b.kind != CmdKind::Build) continue;
            if (b.arg == 18) hasShack = true;
            if (b.arg == 8) hasHumanHut = true;
        }
        check("меню кунгов: рабочий строит Амбар (shack)", hasShack);
        check("меню кунгов: рабочий не строит Избу людей", !hasHumanHut);

        for (int mageType : {5, 6, 14, 15}) {
            UnitState mage;
            mage.id = sim.nextUnitId++;
            mage.type = mageType;
            mage.owner = (mageType >= 14) ? 1 : 0;
            mage.mana = 240;
            mage.alive = true;
            sim.units.push_back(mage);

            const std::vector<CmdButton> mBtns =
                buildCommands(sim, content, {mage.id}, -1, mage.owner);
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
            check("меню мага " + std::to_string(mageType) +
                      ": ровно 6 кнопок",
                  mBtns.size() == 6 && spellCount == 3 && !wrongSpell);
        }
    }

    // 11. Срубленное дерево: тайл 6, клетка снова проходима.
    {
        int fx = -1;
        int fy = -1;
        for (int y = 1; y < content.map.height - 1 && fy < 0; ++y)
            for (int x = 1; x < content.map.width - 1; ++x) {
                const int v = content.map.tile(std::uint16_t(x),
                                               std::uint16_t(y)) & 0x7F;
                if (v >= 61 && v <= 63 && !content.tileRoles.forest.empty()) {
                    bool forest = false;
                    for (int t : content.tileRoles.forest)
                        if (t == v) forest = true;
                    if (!forest) continue;
                } else if (v < 61 || v > 63) {
                    continue;
                }
                fx = x;
                fy = y;
                break;
            }
        check("лес: найдена клетка", fx >= 0);
        if (fx >= 0) {
            check("лес: тайл пня есть в атласе",
                  content.tileRects.byTile.size() > 6 &&
                      content.tileRects.byTile[6].valid());
            SimState sim = initSim(content, simSeed);
            sim.felledTrees.push_back(FelledTree{fx, fy});
            applyFelledTrees(sim, content);
            check("лес: тайл заменён пнём",
                  (content.map.tile(std::uint16_t(fx), std::uint16_t(fy)) &
                   0x7F) == 6);
            check("лес: клетка разблокирована",
                  sim.grid.free(fx, fy));
        }

        // Кромки: вырубка сверху даёт макушку 61, снизу — низ 63.
        if (content.map.width > 10 && content.map.height > 10) {
            const int w = int(content.map.width);
            content.map.tiles[std::size_t(3) * w + 5] = 1;
            content.map.tiles[std::size_t(4) * w + 5] = 61;
            content.map.tiles[std::size_t(5) * w + 5] = 62;
            content.map.tiles[std::size_t(6) * w + 5] = 62;
            content.map.tiles[std::size_t(7) * w + 5] = 63;
            content.map.tiles[std::size_t(8) * w + 5] = 1;

            SimState edgeSim = initSim(content, simSeed);
            edgeSim.felledTrees.push_back(FelledTree{5, 4});
            edgeSim.felledTrees.push_back(FelledTree{5, 7});
            applyFelledTrees(edgeSim, content);
            check("лес: после вырубки сверху сосед стал макушкой (61)",
                  (content.map.tile(5, 5) & 0x7F) == 61);
            check("лес: после вырубки снизу сосед стал низом (63)",
                  (content.map.tile(5, 6) & 0x7F) == 63);
        }
    }

    // 12. Своё здание можно атаковать, шахту — нельзя.
    {
        SimState sim = initSim(content, simSeed);
        int ownBuilding = -1;
        int mine = -1;
        for (const BuildingState& b : sim.buildings) {
            if (!b.alive) continue;
            if (b.owner == content.mission.human && ownBuilding < 0)
                ownBuilding = b.id;
            if (b.type == 255) mine = b.id;
        }
        int attacker = -1;
        for (const UnitState& u : sim.units)
            if (u.alive && u.owner == content.mission.human) {
                attacker = u.id;
                break;
            }
        check("своё здание: есть цель и юнит",
              ownBuilding >= 0 && attacker >= 0);
        if (ownBuilding >= 0 && attacker >= 0)
            check("своё здание: приказ атаки принят",
                  orderAttackBuilding(sim, attacker, ownBuilding));
        if (mine >= 0 && attacker >= 0)
            check("шахта: атака запрещена",
                  !orderAttackBuilding(sim, attacker, mine));
    }

    // 13. Принудительная атака своих — только через force=true.
    {
        SimState sim = initSim(content, simSeed);
        int a = -1;
        int b = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != content.mission.human) continue;
            if (a < 0) {
                u.type = 4;
                a = u.id;
            } else if (b < 0) {
                b = u.id;
                break;
            }
        }
        check("атака: есть два своих юнита", a >= 0 && b >= 0);
        if (a >= 0 && b >= 0) {
            check("атака: без force своих бить нельзя",
                  !orderAttack(sim, a, b, false));
            check("атака: с force=true своих бить можно",
                  orderAttack(sim, a, b, true));
        }
    }

    // 14. Потеря склада: рабочий стоит с грузом, после нового склада — сдаёт.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int woodIdx = content.resources.woodIndex;
        const int woodBefore = sim.pools[side].amount(side, woodIdx);

        int workerId = -1;
        int wx = 15;
        int wy = 15;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.type = 1;
                u.harvestPhase = 2;
                u.harvestMine = false;
                u.harvestX = wx;
                u.harvestY = wy;
                u.carryKind = woodIdx;
                u.carryAmount = 100;
                u.action = UnitAction::Move;
                wx = u.x / kCellUnits;
                wy = u.y / kCellUnits;
                break;
            }
        }

        for (BuildingState& b : sim.buildings)
            if (b.alive && b.owner == side) b.alive = false;

        if (workerId >= 0) {
            for (int t = 0; t < 10; ++t) stepSim(sim, content);
            const UnitState* w = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == workerId) w = &u;
            check("добыча: без склада рабочий стоит с грузом",
                  w && w->action == UnitAction::Idle &&
                      w->carryAmount == 100);

            int sx = -1;
            int sy = -1;
            for (int r = 3; r <= 10 && sx < 0; ++r)
                for (int dy = -r; dy <= r && sx < 0; ++dy)
                    for (int dx = -r; dx <= r && sx < 0; ++dx) {
                        const int cx = wx + dx;
                        const int cy = wy + dy;
                        if (canPlaceBuilding(sim, content, 2, cx, cy)) {
                            sx = cx;
                            sy = cy;
                        }
                    }

            if (sx >= 0) {
                debugBuildBuilding(sim, content, side, 2, sx, sy);
                for (int t = 0; t < 400; ++t) {
                    stepSim(sim, content);
                    if (sim.pools[side].amount(side, woodIdx) > woodBefore)
                        break;
                }
                check("добыча: после новой лесопилки груз сдан",
                      sim.pools[side].amount(side, woodIdx) ==
                          woodBefore + 100);
            }
        }
    }

    // 15. Ближайший склад: лесопилка ближе главного здания.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int woodIdx = content.resources.woodIndex;
        for (BuildingState& b : sim.buildings)
            if (b.owner == side) b.alive = false;

        int workerId = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.x = 30 * kCellUnits + kCellUnits / 2;
                u.y = 30 * kCellUnits + kCellUnits / 2;
                u.type = 1;
                u.harvestPhase = 2;
                u.harvestMine = false;
                u.harvestX = 28;
                u.harvestY = 30;
                u.carryKind = woodIdx;
                u.carryAmount = 100;
                u.action = UnitAction::Idle;
                break;
            }
        }
        if (workerId >= 0) {
            debugBuildBuilding(sim, content, side, 0, 10, 10);
            debugBuildBuilding(sim, content, side, 2, 34, 30);
            stepSim(sim, content);
            const UnitState* w = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == workerId) w = &u;
            check("добыча: выбран ближайший склад (лесопилка)",
                  w && std::abs(w->targetX - 34) <= 3 &&
                      std::abs(w->targetY - 30) <= 3);
        }
    }

    // 16. Руины разрушенного 3×3: оригинальная раскладка 17..25.
    {
        SimState sim = initSim(content, simSeed);
        BuildingState* razed = nullptr;
        for (BuildingState& b : sim.buildings)
            if (b.alive && b.size >= 3) {
                razed = &b;
                break;
            }
        check("руины: найдено 3×3-здание", razed != nullptr);
        if (razed) {
            BuildingState copy = *razed;
            copy.alive = false;
            razed->alive = false;
            sim.razedBuildings.push_back(copy);
            applyDestroyedBuildings(sim, content);
            const int cx = copy.cx;
            const int cy = copy.cy;
            const auto tileAt = [&](int dx, int dy) {
                return content.map.tile(std::uint16_t(cx + dx),
                                        std::uint16_t(cy + dy)) &
                       0x7F;
            };
            check("руины: центр 17", tileAt(0, 0) == 17);
            check("руины: верхний левый 19", tileAt(-1, -1) == 19);
            check("руины: верхний 20", tileAt(0, -1) == 20);
            check("руины: левый 18", tileAt(-1, 0) == 18);
            check("руины: правый нижний 23", tileAt(1, 1) == 23);
            check("руины: клетка проходима", sim.grid.free(cx, cy));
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
        sim.aiWaveTimer = 41;   // AI уменьшит до 40 (= 5 тиков pntACT)
        stepSim(sim, content);

        int activated = 0;
        for (const UnitState& u : sim.units)
            if (u.owner == 1 && u.aiRole == AiRole::WaveRecruit) ++activated;
        check("миссия 113: активирована порция из 16 юнитов",
              activated == 16 && sim.waveActivationOffset == 16);

        for (UnitState& u : sim.units)
            if (u.owner == 1) {
                u.alive = false;
                u.hp = 0;
            }
        stepSim(sim, content);
        check("миссия 113: победа после уничтожения врагов",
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
        check("миссия 208: до 3000 тика штурм не начат",
              !sim.timedAssault);

        stepSim(sim, content);
        bool allAttacking = true;
        bool harvestCanceled = true;
        for (const UnitState& u : sim.units) {
            if (u.owner != 1) continue;
            if (u.aiRole != AiRole::Attacker) allAttacking = false;
            if (u.harvestX >= 0) harvestCanceled = false;
        }
        check("миссия 208: на 3000 тике все юниты ИИ идут в атаку",
              sim.timedAssault && allAttacking && harvestCanceled);

        for (UnitState& u : sim.units)
            if (u.owner == 1) {
                u.alive = false;
                u.hp = 0;
            }
        stepSim(sim, content);
        check("миссия 208: победа после уничтожения врагов",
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
        check("миссия 114: патч активирован, урон варлока = 200",
              sim.bossPatched && bossDamage == 200);

        for (UnitState& u : sim.units)
            if (u.owner == 1) {
                u.alive = false;
                u.hp = 0;
            }
        stepSim(sim, content);
        const int normalDamage = effectiveShot(sim, content, boss);
        check("миссия 114: после гибели босса патч снят и победа",
              !sim.bossPatched && normalDamage == 2 &&
                  sim.outcome == MissionOutcome::Win);
    }

    // 20. Подземелье: дверь ломается за 48 тиков, без леса и кромок.
    {
        Content cave = content;
        cave.levelFile.valid = true;
        cave.levelFile.mapType = 1;
        cave.map.width = 16;
        cave.map.height = 16;
        cave.map.tiles.assign(16 * 16, 1);
        cave.map.tiles[5 * 16 + 8] = 62;
        cave.map.tiles[6 * 16 + 8] = 62;

        SimState sim = initSim(cave, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 7 * kCellUnits + kCellUnits / 2;
        w.y = 6 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        const int woodIdx = cave.resources.woodIndex;
        const int woodBefore = sim.pools[0].amount(0, woodIdx);

        const bool ordered = orderHarvestAt(sim, cave, w.id, 8, 6, false);
        check("подземелье: приказ сломать дверь принят", ordered);

        for (int t = 0; t < 60; ++t) {
            stepSim(sim, cave);
            applyFelledTrees(sim, cave);
        }

        const UnitState* workerAfter = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) workerAfter = &u;
        const int clearedTile = cave.map.tile(8, 6) & 0x7F;
        const int neighborTile = cave.map.tile(8, 5) & 0x7F;

        check("подземелье: проход открыт (тайл 6, проходимо)",
              clearedTile == 6 && sim.grid.free(8, 6));
        check("подземелье: дерево не начислено, рабочий в Idle",
              sim.pools[0].amount(0, woodIdx) == woodBefore &&
                  workerAfter && workerAfter->action == UnitAction::Idle &&
                  workerAfter->carryAmount == 0);
        check("подземелье: кромки леса у соседнего тайла не менялись",
              neighborTile == 62);
    }

    // 21. Стройка: грунт, дорога своего цвета в периметре, лимиты.
    {
        Content roadContent = content;
        roadContent.map.width = 20;
        roadContent.map.height = 20;
        roadContent.map.tiles.assign(20 * 20, 1);

        SimState sim = initSim(roadContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        sim.pools[0].add(0, roadContent.resources.moneyIndex, 5000);
        sim.pools[0].add(0, roadContent.resources.woodIndex, 5000);

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 5 * kCellUnits + kCellUnits / 2;
        w.y = 10 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        int hutId = -1;
        for (const BuildingInfo& bi : roadContent.rules.buildings)
            if (bi.key == "hut") hutId = bi.id;

        if (hutId >= 0) {
            std::string why;
            check("стройка: без дороги рядом запрещена",
                  !canPlaceBuilding(sim, roadContent, hutId, 10, 10, 0) &&
                      !orderBuild(sim, roadContent, w.id, hutId, 10, 10,
                                  &why));

            roadContent.map.tiles[10 * 20 + 11] = 8;
            check("стройка: чужая дорога не подходит",
                  !canPlaceBuilding(sim, roadContent, hutId, 10, 10, 0));

            roadContent.map.tiles[10 * 20 + 11] = 7;
            check("стройка: со своей дорогой разрешена",
                  canPlaceBuilding(sim, roadContent, hutId, 10, 10, 0) &&
                      orderBuild(sim, roadContent, w.id, hutId, 10, 10,
                                 &why));
        }
    }

    // 22. Постройка дорог: очередь builtTiles, 50 золота, тайл 7/8.
    {
        Content pathContent = content;
        pathContent.map.width = 20;
        pathContent.map.height = 20;
        pathContent.map.tiles.assign(20 * 20, 1);

        SimState sim = initSim(pathContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        const int moneyIdx = pathContent.resources.moneyIndex;
        sim.pools[0].add(0, moneyIdx, 200);

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 5;
        mainBld.cy = 5;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);

        std::string why;
        check("дорога: вдали от базы запрещена",
              !orderBuildPath(sim, pathContent, 0, 15, 15, &why));

        const int moneyBefore = sim.pools[0].amount(0, moneyIdx);
        const bool built1 = orderBuildPath(sim, pathContent, 0, 7, 5, &why);
        applyBuiltTiles(sim, pathContent);
        check("дорога: у здания построена за 50 золота",
              built1 &&
                  sim.pools[0].amount(0, moneyIdx) == moneyBefore - 50 &&
                  (pathContent.map.tile(7, 5) & 0x7F) == 7);

        const bool built2 = orderBuildPath(sim, pathContent, 0, 8, 5, &why);
        applyBuiltTiles(sim, pathContent);
        check("дорога: продолжена от существующей дороги",
              built2 && (pathContent.map.tile(8, 5) & 0x7F) == 7);
    }

    // 23. Частокол: 100/75, лимит |dx|<5, тайл 66 и блокировка клетки.
    {
        Content wallContent = content;
        wallContent.map.width = 20;
        wallContent.map.height = 20;
        wallContent.map.tiles.assign(20 * 20, 1);
        wallContent.limits.valid = true;
        wallContent.limits.sides[0].wall = 1;

        SimState sim = initSim(wallContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();
        const int moneyIdx = wallContent.resources.moneyIndex;
        const int woodIdx = wallContent.resources.woodIndex;
        sim.pools[0].add(0, moneyIdx, 500);
        sim.pools[0].add(0, woodIdx, 500);

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 5;
        mainBld.cy = 5;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);

        std::string why;
        check("частокол: на расстоянии 5 от здания запрещён",
              !orderBuildWall(sim, wallContent, 0, 11, 5, &why));

        const int moneyBefore = sim.pools[0].amount(0, moneyIdx);
        const int woodBefore = sim.pools[0].amount(0, woodIdx);
        const bool built = orderBuildWall(sim, wallContent, 0, 10, 5, &why);
        applyBuiltTiles(sim, wallContent);
        check("частокол: построен за 100/75, клетка заблокирована",
              built &&
                  sim.pools[0].amount(0, moneyIdx) == moneyBefore - 100 &&
                  sim.pools[0].amount(0, woodIdx) == woodBefore - 75 &&
                  (wallContent.map.tile(10, 5) & 0x7F) == 66 &&
                  !sim.grid.free(10, 5));

        wallContent.limits.sides[0].wall = 0;
        check("частокол: при hWALL=0 запрещён",
              !canPlaceWall(sim, wallContent, 0, 9, 5));
    }

    // 24. Катапульта разрушает частокол в зоне 3x3.
    {
        Content catContent = content;
        catContent.map.width = 20;
        catContent.map.height = 20;
        catContent.map.tiles.assign(20 * 20, 1);
        catContent.map.tiles[10 * 20 + 10] = 66;
        catContent.map.tiles[10 * 20 + 11] = 66;

        SimState sim = initSim(catContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState cat;
        cat.id = sim.nextUnitId++;
        cat.type = 7;
        cat.owner = 0;
        cat.x = 5 * kCellUnits + kCellUnits / 2;
        cat.y = 10 * kCellUnits + kCellUnits / 2;
        cat.hp = 200;
        cat.alive = true;
        sim.units.push_back(cat);

        UnitState foe;
        foe.id = sim.nextUnitId++;
        foe.type = 13;
        foe.owner = 1;
        foe.x = 10 * kCellUnits + kCellUnits / 2;
        foe.y = 10 * kCellUnits + kCellUnits / 2;
        foe.hp = 200;
        foe.alive = true;
        sim.units.push_back(foe);

        orderAttack(sim, cat.id, foe.id);
        for (int t = 0; t < 120; ++t) {
            stepSim(sim, catContent);
            applyRazedWalls(sim, catContent);
            if ((catContent.map.tile(10, 10) & 0x7F) == 1) break;
        }

        check("катапульта: частокол в эпицентре разрушен и проходим",
              (catContent.map.tile(10, 10) & 0x7F) == 1 &&
                  sim.grid.free(10, 10));
        check("катапульта: соседняя секция получила 1 удар",
              (catContent.map.tile(11, 10) & 0x7F) == 66 &&
                  !sim.grid.free(11, 10));
    }

    // 25. Огонь катапульты по площади/частоколу (orderAttackArea).
    {
        Content areaContent = content;
        areaContent.map.width = 20;
        areaContent.map.height = 20;
        areaContent.map.tiles.assign(20 * 20, 1);
        areaContent.map.tiles[10 * 20 + 12] = 66;

        SimState sim = initSim(areaContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState cat;
        cat.id = sim.nextUnitId++;
        cat.type = 7;
        cat.owner = 0;
        cat.x = 6 * kCellUnits + kCellUnits / 2;
        cat.y = 10 * kCellUnits + kCellUnits / 2;
        cat.hp = 200;
        cat.alive = true;
        sim.units.push_back(cat);

        const bool ordered = orderAttackArea(sim, areaContent, cat.id, 12, 10);
        check("катапульта: приказ огня по клетке (12,10) принят", ordered);

        for (int t = 0; t < 120; ++t) {
            stepSim(sim, areaContent);
            applyRazedWalls(sim, areaContent);
            if ((areaContent.map.tile(12, 10) & 0x7F) == 1) break;
        }

        check("катапульта: частокол снесён огнём по площади",
              (areaContent.map.tile(12, 10) & 0x7F) == 1 &&
                  sim.grid.free(12, 10));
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
        check("софтлок: с деньгами на рабочего игра продолжается",
              sim.outcome == MissionOutcome::None);

        // Забираем деньги: нанять некого и не на что.
        const std::pair<int, int> spendAll[1] = {{moneyIdx, workerCost}};
        sim.pools[0].spend(0, spendAll);
        stepSim(sim, content);
        check("софтлок: без юнитов и денег наступает поражение",
              sim.outcome == MissionOutcome::Lose);
    }

    // 27. Ремонт срывается новым приказом движения.
    {
        SimState sim = initSim(content, simSeed);
        const int side = content.mission.human;
        int workerId = -1;
        int buildingId = -1;
        for (const UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                break;
            }
        }
        for (BuildingState& b : sim.buildings) {
            const BuildingInfo* info = content.rules.building(b.type);
            if (!b.alive || b.owner != side || !info || info->key == "mine")
                continue;
            b.hp = info->health / 2;
            buildingId = b.id;
            break;
        }
        if (workerId >= 0 && buildingId >= 0) {
            auto findWorker = [&]() -> UnitState* {
                for (UnitState& u : sim.units)
                    if (u.id == workerId) return &u;
                return nullptr;
            };
            sim.pools[0].add(0, content.resources.moneyIndex, 500);
            sim.pools[0].add(0, content.resources.woodIndex, 500);
            check("ремонт: приказ на прерывание принят",
                  orderRepair(sim, content, workerId, buildingId));
            for (int i = 0; i < 10; ++i) stepSim(sim, content);

            const UnitState* w = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == workerId) w = &u;
            int tx = -1;
            int ty = -1;
            if (w) {
                const int wx = w->x / kCellUnits;
                const int wy = w->y / kCellUnits;
                for (int r = 2; r <= 6 && tx < 0; ++r)
                    for (int dy = -r; dy <= r && tx < 0; ++dy)
                        for (int dx = -r; dx <= r; ++dx) {
                            if (!sim.grid.free(wx + dx, wy + dy)) continue;
                            tx = wx + dx;
                            ty = wy + dy;
                            break;
                        }
            }
            if (tx >= 0) {
                check("ремонт: новый приказ движения принят",
                      orderMove(sim, workerId, tx, ty));
                check("ремонт: приказ ремонта снят",
                      findWorker()->repairBuildingId < 0);
                for (int i = 0; i < 8; ++i) stepSim(sim, content);
                const UnitState* after = findWorker();
                check("ремонт: рабочий больше не приклеен к зданию",
                      after && after->action != UnitAction::Repair);
            }
        }
    }

    // 28. Рубка: обход острова, район приказа и распределение группы.
    {
        Content fContent = content;
        fContent.map.width = 24;
        fContent.map.height = 24;
        fContent.map.tiles.assign(24 * 24, 1);

        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const int wx = 6 + dx;
                const int wy = 5 + dy;
                fContent.map.tiles[std::size_t(wy) * 24 +
                                   std::size_t(wx)] =
                    (dx == 0 && dy == 0) ? 63 : 56;
            }
        fContent.map.tiles[10 * 24 + 3] = 63;
        fContent.map.tiles[10 * 24 + 2] = 63;
        fContent.map.tiles[10 * 24 + 15] = 63;
        fContent.map.tiles[10 * 24 + 16] = 63;

        SimState sim = initSim(fContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        BuildingState mainBld;
        mainBld.id = sim.nextBuildingId++;
        mainBld.type = 0;
        mainBld.owner = 0;
        mainBld.cx = 5;
        mainBld.cy = 10;
        mainBld.size = 3;
        mainBld.hp = 200;
        mainBld.alive = true;
        sim.buildings.push_back(mainBld);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                sim.grid.blocked[std::size_t(10 + dy) * 24 +
                                 std::size_t(5 + dx)] = 1;

        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 6 * kCellUnits + kCellUnits / 2;
        w.y = 8 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        check("лес: приказ рубить принят",
              orderHarvest(sim, fContent, w.id, false));
        const UnitState* worker = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) worker = &u;
        check("лес: дерево на недоступном острове пропущено",
              worker && !(worker->harvestX == 6 && worker->harvestY == 5));

        check("лес: приказ на рощу (15,10) принят",
              orderHarvestAt(sim, fContent, w.id, 15, 10, false));
        const int woodIdx = fContent.resources.woodIndex;
        const int woodStart = sim.pools[0].amount(0, woodIdx);
        for (int t = 0; t < 2000; ++t) {
            stepSim(sim, fContent);
            applyFelledTrees(sim, fContent);
            if (sim.pools[0].amount(0, woodIdx) > woodStart) break;
        }
        stepSim(sim, fContent);
        worker = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) worker = &u;
        check("лес: рабочий вернулся в район приказа (16,10)",
              worker && worker->harvestX == 16 && worker->harvestY == 10);

        // Клик в глубь чащи: цель — доступная кромка, origin — центр.
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const int fx = 19 + dx;
                const int fy = 19 + dy;
                fContent.map.tiles[std::size_t(fy) * 24 +
                                   std::size_t(fx)] =
                    (dx == 0 && dy == 0) ? 62 : 63;
                sim.grid.blocked[std::size_t(fy) * 24 +
                                 std::size_t(fx)] = 1;
            }
        const bool deepOk = orderHarvestAt(sim, fContent, w.id, 19, 19, false);
        worker = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) worker = &u;
        check("лес: клик в глубь чащи перенаправлен на кромку",
              deepOk && worker && worker->harvestOriginX == 19 &&
                  worker->harvestOriginY == 19 &&
                  !(worker->harvestX == 19 && worker->harvestY == 19) &&
                  worker->action == UnitAction::Move && !worker->path.empty());

        // Два рабочих из группы получают разные деревья.
        UnitState w2;
        w2.id = sim.nextUnitId++;
        w2.type = 0;
        w2.owner = 0;
        w2.x = 7 * kCellUnits + kCellUnits / 2;
        w2.y = 8 * kCellUnits + kCellUnits / 2;
        w2.hp = 50;
        w2.alive = true;
        sim.units.push_back(w2);

        const std::vector<int> group{w.id, w2.id};
        const int assigned = orderGroupHarvestAt(sim, fContent, group, 19, 19);
        const UnitState* u1 = nullptr;
        const UnitState* u2 = nullptr;
        for (const UnitState& u : sim.units) {
            if (u.id == w.id) u1 = &u;
            if (u.id == w2.id) u2 = &u;
        }
        check("лес: группа получила разные деревья",
              assigned == 2 && u1 && u2 &&
                  (u1->harvestX != u2->harvestX ||
                   u1->harvestY != u2->harvestY));

        orderStop(sim, w.id);
        orderStop(sim, w2.id);
        const int autoAssigned = orderGroupHarvest(sim, fContent, group, false);
        u1 = nullptr;
        u2 = nullptr;
        for (const UnitState& u : sim.units) {
            if (u.id == w.id) u1 = &u;
            if (u.id == w2.id) u2 = &u;
        }
        check("лес: orderGroupHarvest распределил группу",
              autoAssigned == 2 && u1 && u2 && u1->harvestX >= 0 &&
                  u2->harvestX >= 0 &&
                  (u1->harvestX != u2->harvestX ||
                   u1->harvestY != u2->harvestY));

        // Проверка 6: групповой приказ на шахту.
        orderStop(sim, w.id);
        orderStop(sim, w2.id);
        int mineType = -1;
        for (const BuildingInfo& bi : fContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;
        if (mineType >= 0) {
            placeBuildingTiles(fContent.map, 78, 3, 12, 5);
            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 12;
            mineBld.cy = 5;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(5 + dy) * 24 +
                                     std::size_t(12 + dx)] = 1;

            const int mineAssigned =
                orderGroupHarvest(sim, fContent, group, true);
            u1 = nullptr;
            u2 = nullptr;
            for (const UnitState& u : sim.units) {
                if (u.id == w.id) u1 = &u;
                if (u.id == w2.id) u2 = &u;
            }
            check("шахта: orderGroupHarvest отправил всю группу на рудник",
                  mineAssigned == 2 && u1 && u2 && u1->harvestMine &&
                      u1->harvestX == 12 && u1->harvestY == 5 &&
                      u2->harvestMine && u2->harvestX == 12 &&
                      u2->harvestY == 5);
        }
    }

    // 29. Позиционирование лесоруба: поворот к дереву, смена цели и fallback.
    {
        Content hContent = content;
        hContent.map.width = 16;
        hContent.map.height = 16;
        hContent.map.tiles.assign(16 * 16, 1);
        // Два дерева рядом: (10,8) и (10,9).
        hContent.map.tiles[8 * 16 + 10] = 61;
        hContent.map.tiles[9 * 16 + 10] = 63;

        SimState sim = initSim(hContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        // Два рабочих у дерева (10,8): у w1 задаём направление «вниз» (0),
        // чтобы проверить разворот на восток (2 — вправо, к (10,8)).
        UnitState w1;
        w1.id = sim.nextUnitId++;
        w1.type = 0;
        w1.owner = 0;
        w1.x = 9 * kCellUnits + kCellUnits / 2;
        w1.y = 8 * kCellUnits + kCellUnits / 2;
        w1.direction = 0;
        w1.hp = 50;
        w1.alive = true;
        sim.units.push_back(w1);

        UnitState w2;
        w2.id = sim.nextUnitId++;
        w2.type = 0;
        w2.owner = 0;
        w2.x = 9 * kCellUnits + kCellUnits / 2;
        w2.y = 7 * kCellUnits + kCellUnits / 2;
        w2.direction = 0;
        w2.hp = 50;
        w2.alive = true;
        sim.units.push_back(w2);

        orderHarvestAt(sim, hContent, w1.id, 10, 8, false);
        orderHarvestAt(sim, hContent, w2.id, 10, 8, false);
        for (int t = 0; t < 20; ++t) stepSim(sim, hContent);

        const UnitState* u1 = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w1.id) u1 = &u;
        check("лес: рабочий повернулся лицом к дереву (направление восток)",
              u1 && u1->action == UnitAction::Harvest && u1->direction == 2);

        // Имитируем срубку (10,8): оба переходят на единственное оставшееся (10,9).
        sim.felledTrees.push_back(FelledTree{10, 8});
        applyFelledTrees(sim, hContent);

        for (int t = 0; t < 5; ++t) stepSim(sim, hContent);
        const UnitState* u2 = nullptr;
        u1 = nullptr;
        for (const UnitState& u : sim.units) {
            if (u.id == w1.id) u1 = &u;
            if (u.id == w2.id) u2 = &u;
        }
        check("лес: после срубки fallback на единственное занятое дерево",
              u1 && u2 && u1->harvestX == 10 && u1->harvestY == 9 &&
                  u2->harvestX == 10 && u2->harvestY == 9);

        // Добавляем второе свободное дерево (11,9): третий рабочий w3 должен
        // выбрать свободное (11,9), а не занятое (10,9).
        hContent.map.tiles[9 * 16 + 11] = 63;
        sim.grid.blocked[9 * 16 + 11] = 1;

        UnitState w3;
        w3.id = sim.nextUnitId++;
        w3.type = 0;
        w3.owner = 0;
        w3.x = 11 * kCellUnits + kCellUnits / 2;
        w3.y = 8 * kCellUnits + kCellUnits / 2;
        w3.hp = 50;
        w3.alive = true;
        sim.units.push_back(w3);

        orderHarvest(sim, hContent, w3.id, false);
        const UnitState* u3 = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w3.id) u3 = &u;
        check("лес: при наличии свободного дерева оно выбрано вместо занятого",
              u3 && u3->harvestX == 11 && u3->harvestY == 9);
    }

    // 30. Выход рабочего из плотно окружённой шахты.
    {
        Content mineContent = content;
        mineContent.map.width = 20;
        mineContent.map.height = 20;
        mineContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mineContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mineContent.map, 78, 3, 10, 10);

            SimState sim = initSim(mineContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 10;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 10;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);

            // Блокируем саму шахту 3x3 и кольцо препятствий до радиуса 5,
            // оставляя свободный проход только на расстоянии 6 клеток.
            for (int dy = -5; dy <= 5; ++dy) {
                for (int dx = -5; dx <= 5; ++dx) {
                    const int gx = 10 + dx;
                    const int gy = 10 + dy;
                    sim.grid.blocked[std::size_t(gy) * 20 + std::size_t(gx)] =
                        1;
                }
            }

            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            w.harvestX = 10;
            w.harvestY = 10;
            w.harvestMine = true;
            w.harvestPhase = 1;
            w.harvestTimer = 1;
            w.inside = true;
            sim.units.push_back(w);

            // 1. Завершение цикла в шахте: рабочий выходит за кольцо радиуса 5.
            stepSim(sim, mineContent);
            const UnitState* afterMine = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == w.id) afterMine = &u;
            const int ax = afterMine ? afterMine->x / kCellUnits : 10;
            const int ay = afterMine ? afterMine->y / kCellUnits : 10;
            check("шахта: рабочий вышел за кольцо препятствий (R > 5)",
                  afterMine && !afterMine->inside && sim.grid.free(ax, ay) &&
                      (std::abs(ax - 10) > 5 || std::abs(ay - 10) > 5));

            // 2. Отмена добычи (orderStop) внутри окружённой шахты.
            for (UnitState& u : sim.units)
                if (u.id == w.id) {
                    u.x = 10 * kCellUnits + kCellUnits / 2;
                    u.y = 10 * kCellUnits + kCellUnits / 2;
                    u.harvestX = 10;
                    u.harvestY = 10;
                    u.harvestMine = true;
                    u.harvestPhase = 1;
                    u.inside = true;
                }
            orderStop(sim, w.id);
            afterMine = nullptr;
            for (const UnitState& u : sim.units)
                if (u.id == w.id) afterMine = &u;
            const int sx = afterMine ? afterMine->x / kCellUnits : 10;
            const int sy = afterMine ? afterMine->y / kCellUnits : 10;
            check("шахта: orderStop выводит рабочего за препятствия",
                  afterMine && !afterMine->inside && sim.grid.free(sx, sy));
        }
    }

    // 31. Сглаживание маршрута, отказ ремонта и блокировка стройплощадки.
    {
        Content bContent = content;
        bContent.map.width = 20;
        bContent.map.height = 20;
        bContent.map.tiles.assign(20 * 20, 1);

        SimState sim = initSim(bContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        // 1. Сглаживание маршрута на открытом поле: из (2,2) в (12,6)
        // без препятствий должно остаться значительно меньше точек, чем 10.
        const std::vector<int> path = findPath(sim.grid, 2, 2, 12, 6);
        check("путь: маршрут сглажен (меньше опорных точек)",
              !path.empty() && path.size() < 4);

        // 2. Ремонт: отказ на чужом здании, недострое и остановка при нехватке ресурсов.
        UnitState w;
        w.id = sim.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 5 * kCellUnits + kCellUnits / 2;
        w.y = 5 * kCellUnits + kCellUnits / 2;
        w.hp = 50;
        w.alive = true;
        sim.units.push_back(w);

        BuildingState enemyBld;
        enemyBld.id = sim.nextBuildingId++;
        enemyBld.type = 0;
        enemyBld.owner = 1;
        enemyBld.cx = 8;
        enemyBld.cy = 5;
        enemyBld.size = 3;
        enemyBld.hp = 50;
        enemyBld.alive = true;
        sim.buildings.push_back(enemyBld);

        BuildingState unfinished;
        unfinished.id = sim.nextBuildingId++;
        unfinished.type = 0;
        unfinished.owner = 0;
        unfinished.cx = 8;
        unfinished.cy = 10;
        unfinished.size = 3;
        unfinished.hp = 50;
        unfinished.buildProgress = 40;
        unfinished.alive = true;
        sim.buildings.push_back(unfinished);

        BuildingState ownDamaged;
        ownDamaged.id = sim.nextBuildingId++;
        ownDamaged.type = 0;
        ownDamaged.owner = 0;
        ownDamaged.cx = 6;
        ownDamaged.cy = 5;
        ownDamaged.size = 3;
        ownDamaged.hp = 50;
        ownDamaged.alive = true;
        sim.buildings.push_back(ownDamaged);

        std::string why;
        check("ремонт: чужое здание отклонено",
              !orderRepair(sim, bContent, w.id, enemyBld.id, &why));
        const bool resumed =
            orderRepair(sim, bContent, w.id, unfinished.id, &why);
        const UnitState* wResume = sim.findUnit(w.id);
        check("стройка: недостроенное здание можно достроить",
              resumed && wResume && wResume->buildId == unfinished.id &&
                  wResume->buildTicksLeft == 40);
        orderStop(sim, w.id);

        // Даём ресурсов ровно на 2 тика ремонта (2 золота и 3 леса за тик = 4 и 6).
        const int moneyIdx = bContent.resources.moneyIndex;
        const int woodIdx = bContent.resources.woodIndex;
        const int curMoney = sim.pools[0].amount(0, moneyIdx);
        const int curWood = sim.pools[0].amount(0, woodIdx);
        if (curMoney > 0) {
            const std::pair<int, int> s[1] = {{moneyIdx, curMoney}};
            sim.pools[0].spend(0, s);
        }
        if (curWood > 0) {
            const std::pair<int, int> s[1] = {{woodIdx, curWood}};
            sim.pools[0].spend(0, s);
        }
        sim.pools[0].add(0, moneyIdx, 4);
        sim.pools[0].add(0, woodIdx, 6);

        check("ремонт: приказ на своё здание принят",
              orderRepair(sim, bContent, w.id, ownDamaged.id, &why));
        for (int t = 0; t < 35; ++t) stepSim(sim, bContent);

        const UnitState* wAfter = nullptr;
        for (const UnitState& u : sim.units)
            if (u.id == w.id) wAfter = &u;
        const BuildingState* bAfter = nullptr;
        for (const BuildingState& b : sim.buildings)
            if (b.id == ownDamaged.id) bAfter = &b;

        check("ремонт: восстановил 2 HP и остановился без ресурсов",
              bAfter && bAfter->hp == 52 && wAfter &&
                  wAfter->action == UnitAction::Idle &&
                  wAfter->repairBuildingId < 0);
    }

    // 32. Вместимость рудника: не более 2 крестьян внутри одновременно.
    {
        Content mineContent = content;
        mineContent.map.width = 20;
        mineContent.map.height = 20;
        mineContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mineContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mineContent.map, 78, 3, 10, 10);

            SimState sim = initSim(mineContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 10;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(10 + dy) * 20 +
                                     std::size_t(10 + dx)] = 1;

            // Ставим трёх рабочих прямо у входа в шахту (в пределах 2 клеток от центра).
            int ids[3] = {-1, -1, -1};
            for (int i = 0; i < 3; ++i) {
                UnitState w;
                w.id = sim.nextUnitId++;
                w.type = 0;
                w.owner = 0;
                w.x = (8 + i) * kCellUnits + kCellUnits / 2;
                w.y = 8 * kCellUnits + kCellUnits / 2;
                w.hp = 50;
                w.alive = true;
                ids[i] = w.id;
                sim.units.push_back(w);
            }

            for (int id : ids) orderHarvestAt(sim, mineContent, id, 10, 10, true);
            for (int t = 0; t < 5; ++t) stepSim(sim, mineContent);

            int insideCount = 0;
            int waitingCount = 0;
            for (const UnitState& u : sim.units) {
                if (u.inside) ++insideCount;
                else if (u.harvestMine && u.harvestPhase == 0) ++waitingCount;
            }
            check("шахта: внутри ровно 2 крестьянина, 3-й ждёт снаружи",
                  insideCount == 2 && waitingCount == 1);

            // Прокручиваем до выхода первых двух — 3-й должен зайти внутрь.
            for (int t = 0; t < mineContent.resources.mineTicks + 2; ++t)
                stepSim(sim, mineContent);

            bool thirdEntered = false;
            for (const UnitState& u : sim.units)
                if (u.id == ids[2] && u.inside) thirdEntered = true;
            check("шахта: после выхода рабочего 3-й зашёл внутрь",
                  thirdEntered);

            // Групповой приказ на шахту издали: 3-й рабочий упирается в очередь
            // на подходе (в 3 клетках), ждёт выхода и затем заходит внутрь.
            for (int i = 0; i < 3; ++i) {
                orderStop(sim, ids[i]);
                if (UnitState* u = sim.findUnit(ids[i])) {
                    u->inside = false;
                    u->type = 0;
                    u->baseType = -1;
                    u->x = (4 + i) * kCellUnits + kCellUnits / 2;
                    u->y = 10 * kCellUnits + kCellUnits / 2;
                }
            }
            const std::vector<int> group3{ids[0], ids[1], ids[2]};
            orderGroupHarvest(sim, mineContent, group3, true);
            bool thirdEnteredFromAfar = false;
            for (int t = 0; t < mineContent.resources.mineTicks + 80; ++t) {
                stepSim(sim, mineContent);
                const UnitState* u3 = sim.findUnit(ids[2]);
                if (u3 && u3->inside) thirdEnteredFromAfar = true;
            }
            check("шахта: 3-й рабочий из группы дождался очереди и зашёл",
                  thirdEnteredFromAfar);
        }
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
        initFog(fog, 20, 20);
        updateFog(fog, sim, fogRes.rules, 0);

        const std::vector<int> group{w.id};
        check("туман: приказ H/G игнорирует неразведанный лес",
              orderGroupHarvest(sim, fogRes, group, false, &fog) == 0 &&
                  !orderHarvest(sim, fogRes, w.id, false, &fog) &&
                  !orderHarvestAt(sim, fogRes, w.id, 15, 15, false, &fog));

        fogReveal(fog, 15, 15, 2);
        check("туман: после разведки приказ H/G принят",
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
        check("шрифт: 4-байтовый UTF-8 считается одним глифом",
              wEmoji == 24 && wTrunc == 16);
        check("шрифт: fitText обрезает UTF-8 по границам символов",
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
        check("sim: O(1)-поиск findUnit находит по id",
              idxSim.findUnit(106) != nullptr &&
                  idxSim.findUnit(106)->id == 106);
        // Удаляем элемент из середины и проверяем инвалидацию индекса.
        idxSim.units.erase(idxSim.units.begin() + 1);
        check("sim: findUnit перестраивается после erase",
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

        const std::string path = "core_test_research_order.json";
        const std::string serr = data::saveGame(sim, content, path);
        check("сейв: сохранение веток исследований", serr.empty());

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
        check("сейв: порядок веток в JSON [archer, blade, shield, ...]",
              rawOrderOk);

        Content copy = content;
        SimState loaded;
        const std::string lerr = data::loadGame(loaded, copy, path);
        check("сейв: загрузка восстановила уровни веток",
              lerr.empty() && loaded.research[0].archer == 1 &&
                  loaded.research[0].blade == 2 &&
                  loaded.research[0].shield == 3 &&
                  loaded.research[0].development == 4);
        std::filesystem::remove(std::filesystem::u8path(path));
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
            const std::string path = "core_test_stashed_cargo.json";
            const std::string serr = data::saveGame(sim, content, path);
            Content copy = content;
            SimState loaded;
            const std::string lerr = data::loadGame(loaded, copy, path);
            const UnitState* lu = loaded.findUnit(unitId);
            const bool cargoOk =
                serr.empty() && lerr.empty() && lu &&
                lu->stashedCarryType == 7 && lu->stashedCarryKind == 1 &&
                lu->stashedCarryAmount == 3 &&
                lu->stashedHarvestX == 12 && lu->stashedHarvestY == 13 &&
                lu->stashedHarvestOriginX == 11 &&
                lu->stashedHarvestOriginY == 10 &&
                lu->stashedHarvestMine;
            check("сейв: отложенный груз рабочего восстановлен", cargoOk);

            const bool razedOk =
                loaded.razedBuildings.size() == 1 &&
                loaded.razedBuildings[0].id == razed.id &&
                loaded.razedBuildings[0].cx == 20 &&
                loaded.razedBuildings[0].cy == 21 &&
                loaded.razedBuildings[0].buildProgress == 2 &&
                loaded.razedBuildings[0].stock == 4 &&
                loaded.razedBuildings[0].canceled;
            check("сейв: очередь руин восстановлена", razedOk);
            std::filesystem::remove(std::filesystem::u8path(path));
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
        check("occupancy: юнит найден в клетке (8,9)",
              firstIdx == 0 && occSim.units[std::size_t(firstIdx)].id == 10 &&
                  occSim.firstUnitAtCell(9, 9) == -1);

        // Перемещаем юнита и перестраиваем индекс.
        occSim.units[0].x = 9 * kCellUnits + kCellUnits / 2;
        occSim.rebuildOccupancy();
        check("occupancy: после сдвига старая клетка пуста, новая занята",
              occSim.firstUnitAtCell(8, 9) == -1 &&
                  occSim.firstUnitAtCell(9, 9) == 0);

        // Проверка загрузки рамок и координат для зимнего биома (w4land).
        TileRects w4Rects;
        BuildingFrames w4Frames;
        const std::string rErr = loadTileRects(
            "assets/data/tile_rects.json", "w4land", w4Rects);
        const std::string fErr = loadBuildingFrames(
            "assets/data/building_frames.json", "w4land", w4Frames);
        check("биом: смена на w4land загружает tile_rects и building_frames",
              rErr.empty() && fErr.empty() && !w4Rects.byTile.empty() &&
                  !w4Frames.byTile.empty());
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
            check("панель: кнопка исследования показывает прогресс (~50%)",
                  started && foundResBtn);
        }
    }

    // 38. Плотно окружённый рудник: рабочий ждёт освобождения периметра и входит.
    {
        Content mContent = content;
        mContent.map.width = 20;
        mContent.map.height = 20;
        mContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mContent.map, 78, 3, 8, 10);

            SimState sim = initSim(mContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 8;
            mineBld.cy = 10;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(10 + dy) * 20 +
                                     std::size_t(8 + dx)] = 1;

            // Плотно занимаем весь периметр r=2 вокруг шахты (8,10) солдатами.
            int blockerId = -1;
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    if (std::abs(dx) != 2 && std::abs(dy) != 2) continue;
                    UnitState guard;
                    guard.id = sim.nextUnitId++;
                    guard.type = 4;
                    guard.owner = 0;
                    guard.x = (8 + dx) * kCellUnits + kCellUnits / 2;
                    guard.y = (10 + dy) * kCellUnits + kCellUnits / 2;
                    guard.hp = 70;
                    guard.alive = true;
                    if (dx == 2 && dy == 0) blockerId = guard.id;
                    sim.units.push_back(guard);
                }
            }

            // Отправляем рабочего на временно заблокированный рудник.
            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 13 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            const int wId = w.id;
            sim.units.push_back(w);

            orderHarvestAt(sim, mContent, wId, 8, 10, true);
            for (int t = 0; t < 30; ++t) stepSim(sim, mContent);

            // Освобождаем одну клетку периметра (10,10) — рабочий должен войти.
            if (UnitState* b = sim.findUnit(blockerId)) {
                b->x = 2 * kCellUnits + kCellUnits / 2;
                b->y = 2 * kCellUnits + kCellUnits / 2;
            }
            bool enteredAfterClear = false;
            for (int t = 0; t < 80; ++t) {
                stepSim(sim, mContent);
                const UnitState* lw = sim.findUnit(wId);
                if (lw && lw->inside) enteredAfterClear = true;
            }
            check("рудник: после освобождения периметра рабочий зашёл в шахту",
                  enteredAfterClear);
        }
    }

    // 39. Каденция ударов воина и наследование бонуса «Клинка» для героев.
    {
        Content cContent = content;
        for (UnitStats& us : cContent.rules.units) {
            if (us.id == 4) {
                us.attack = 3;
                us.strikeTicks = 3;
                us.afterStrikeTicks = 4;
            }
        }
        SimState sim = initSim(cContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        UnitState hero;
        hero.id = sim.nextUnitId++;
        hero.type = 22;
        hero.owner = 0;
        hero.alive = true;
        sim.research[0].blade = 2;
        check("бой: безоружный герой (Князь) не получает атаку от Клинка",
              effectiveForce(sim, cContent, hero) == 0);
        for (UnitStats& us : cContent.rules.units)
            if (us.id == 22) us.attack = 8;
        check("бой: вооружённый герой сохраняет базовую силу и бонус Клинка",
              effectiveForce(sim, cContent, hero) >= 10);

        UnitState warrior;
        warrior.id = sim.nextUnitId++;
        warrior.type = 4;
        warrior.owner = 0;
        warrior.x = 5 * kCellUnits + kCellUnits / 2;
        warrior.y = 5 * kCellUnits + kCellUnits / 2;
        warrior.hp = 100;
        warrior.alive = true;
        sim.units.push_back(warrior);

        UnitState dummy;
        dummy.id = sim.nextUnitId++;
        dummy.type = 4;
        dummy.owner = 1;
        dummy.x = 6 * kCellUnits + kCellUnits / 2;
        dummy.y = 5 * kCellUnits + kCellUnits / 2;
        dummy.hp = 500;
        dummy.defense = 0;
        dummy.alive = true;
        sim.units.push_back(dummy);

        orderAttack(sim, warrior.id, dummy.id);
        // За 28 тиков при strike=3, afterStrike=4 (период 7 тиков)
        // воин должен сделать ровно 4 удара (на тиках 2, 9, 16, 23).
        for (int t = 0; t < 28; ++t) stepSim(sim, cContent);
        const UnitState* dAfter = sim.findUnit(dummy.id);
        check("бой: каденция воина без холостых тиков (4 удара за 28 тиков)",
              dAfter && dAfter->hp < 500 && (500 - dAfter->hp) >= 9);
    }

    // 40. Регрессия: чтение секции panel.queue_badge из ui.json.
    {
        const std::string path = "core_test_ui_badge.json";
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
        check("ui_config: параметры panel.queue_badge читаются из JSON",
              defaultOk && loadedOk);
        std::filesystem::remove(std::filesystem::u8path(path));
    }

    // 40б. Регрессия: секция screens и разрешение путей UiScreens.
    {
        const std::string path = "core_test_ui_screens.json";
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
        check("ui_config: секция screens и resolve работают корректно",
              loadedOk);
        std::filesystem::remove(std::filesystem::u8path(path));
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
            check("панель избы: две строки «Пища / Люди», без лишних кнопок",
                  foodStr == "Пища: " + fmt2(4 * houses + 1) &&
                      peopleStr == "Люди: " + fmt2(expectedPeople) &&
                      otherNonEmpty == 0);

            // Проверяем, что drawCommands возвращает 6 прямоугольников клика
            // (иначе клик по плашке «Люди» проваливался бы мимо панели).
            FontAtlas dummyFont;
            UnitAtlas dummyUnits;
            TileAtlas dummyTiles;
            const std::vector<SDL_FRect> rects = drawCommands(
                nullptr, dummyFont, dummyUnits, dummyTiles, cmds,
                gUi.panel.buildingButtons, 1000.0f, 0.0f, 3.75f);
            check("панель избы: drawCommands возвращает 6 прямоугольников клика",
                  rects.size() == 6);
        }
    }

    // 42. Выход рабочего из рудника со стороны входа (а не всегда сверху слева).
    {
        Content mContent = content;
        mContent.map.width = 20;
        mContent.map.height = 20;
        mContent.map.tiles.assign(20 * 20, 1);

        int mineType = -1;
        for (const BuildingInfo& bi : mContent.rules.buildings)
            if (bi.key == "mine") mineType = bi.id;

        if (mineType >= 0) {
            placeBuildingTiles(mContent.map, 78, 3, 8, 8);
            SimState sim = initSim(mContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            BuildingState mineBld;
            mineBld.id = sim.nextBuildingId++;
            mineBld.type = mineType;
            mineBld.owner = 2;
            mineBld.cx = 8;
            mineBld.cy = 8;
            mineBld.size = 3;
            mineBld.hp = 1000;
            mineBld.stock = 50;
            mineBld.alive = true;
            sim.buildings.push_back(mineBld);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    sim.grid.blocked[std::size_t(8 + dy) * 20 +
                                     std::size_t(8 + dx)] = 1;

            // Рабочий заходит снизу справа (10, 10) и должен выйти там же.
            UnitState w;
            w.id = sim.nextUnitId++;
            w.type = 0;
            w.owner = 0;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            const int wId = w.id;
            sim.units.push_back(w);

            orderHarvestAt(sim, mContent, wId, 8, 8, true);
            for (int t = 0; t < mContent.resources.mineTicks + 5; ++t)
                stepSim(sim, mContent);
            const UnitState* wAfter = sim.findUnit(wId);
            check("рудник: рабочий вышел в точке входа (10,10)",
                  wAfter && !wAfter->inside &&
                      wAfter->x / kCellUnits == 10 &&
                      wAfter->y / kCellUnits == 10);
        }
    }

    // 43. Крестьянин с золотом: сохранение груза при orderMove, сдача и меню.
    {
        SimState sim = initSim(content, simSeed);
        const int side = 0;
        const int moneyIdx = content.resources.moneyIndex;
        const int moneyBefore = sim.pools[side].amount(side, moneyIdx);

        int workerId = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != side) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.baseType = u.type;
                u.type = 2;   // крестьянин с мешком золота
                u.carryKind = moneyIdx;
                u.carryAmount = 100;
                u.harvestMine = true;
                u.harvestPhase = 2;
                break;
            }
        }
        check("груз: найден рабочий для проверки", workerId >= 0);
        if (workerId >= 0) {
            // Для шести слотов нужна лесопилка: страница «Постройки+» иначе скрыта.
            bool hasSawmill = false;
            for (const BuildingState& b : sim.buildings)
                if (b.alive && b.owner == side) {
                    const BuildingInfo* bi = content.rules.building(b.type);
                    if (bi && (bi->key == "sawmill" ||
                               bi->key == "sawmill_kungi"))
                        hasSawmill = true;
                }
            if (!hasSawmill) {
                for (const BuildingInfo& bi : content.rules.buildings)
                    if (bi.key == "sawmill") {
                        BuildingState saw;
                        saw.id = sim.nextBuildingId++;
                        saw.type = bi.id;
                        saw.owner = side;
                        saw.cx = 8;
                        saw.cy = 8;
                        saw.size = bi.size;
                        saw.hp = bi.health;
                        saw.buildProgress = 0;
                        saw.alive = true;
                        sim.buildings.push_back(saw);
                        break;
                    }
            }

            // Меню типа 2: 6 кнопок, включая Deliver (22) и DropCargo (23).
            const std::vector<CmdButton> btns =
                buildCommands(sim, content, {workerId}, -1, side);
            check("меню крестьянина с золотом: 6 слотов, сдача, сброс и постройки",
                  btns.size() == 6 &&
                      btns[1].kind == CmdKind::Deliver && btns[1].enabled &&
                      btns[2].kind == CmdKind::DropCargo && btns[2].enabled &&
                      btns[3].kind == CmdKind::Page && btns[3].arg == 4 &&
                      btns[3].enabled);
            // Ремонт готового здания с золотом в руках запрещён.
            for (const BuildingState& b : sim.buildings) {
                if (b.alive && b.owner == side && b.type >= 0 &&
                    b.buildProgress == 0) {
                    std::string why;
                    check("груз: ремонт с золотом в руках запрещён",
                          !orderRepair(sim, content, workerId, b.id, &why));
                    break;
                }
            }

            // Приказ идти не уничтожает золото в руках.
            orderMove(sim, workerId, 25, 25);
            const UnitState* w = sim.findUnit(workerId);
            check("груз: при orderMove золото в руках сохранено",
                  w && w->type == 2 && w->carryAmount == 100 &&
                      w->harvestX < 0);

            // Отправка на склад с помощью orderDeliverCargo начисляет золото.
            check("груз: orderDeliverCargo принят",
                  orderDeliverCargo(sim, content, workerId));
            for (int t = 0; t < 1500; ++t) {
                stepSim(sim, content);
                if (sim.pools[side].amount(side, moneyIdx) > moneyBefore) break;
            }
            w = sim.findUnit(workerId);
            check("груз: золото сдано на склад, вид вернулся в обычного рабочего",
                  sim.pools[side].amount(side, moneyIdx) == moneyBefore + 100 &&
                      w && w->type == 0 && w->carryAmount == 0);
        }
    }

    // 44. Совместная стройка и дубликаты при подходе издали.
    {
        Content coopContent = content;
        coopContent.map.width = 24;
        coopContent.map.height = 24;
        coopContent.map.tiles.assign(24 * 24, 1);

        int fortId = -1;
        int fortTile = -1;
        for (const BuildingInfo& bi : coopContent.rules.buildings) {
            if (bi.key == "fort") {
                fortId = bi.id;
                fortTile = bi.tile;
                break;
            }
        }

        if (fortId >= 0) {
            // Дорога рядом с площадкой (12, 12) для 3x3 здания.
            coopContent.map.tiles[12 * 24 + 14] = 7;

            SimState sim = initSim(coopContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();
            sim.pools[0].add(0, coopContent.resources.moneyIndex, 10000);
            sim.pools[0].add(0, coopContent.resources.woodIndex, 10000);

            // Сценарий А: w1 начинает стройку, w2 подключается через orderRepair.
            UnitState w1;
            w1.id = sim.nextUnitId++;
            w1.type = 0;
            w1.owner = 0;
            w1.x = 10 * kCellUnits + kCellUnits / 2;
            w1.y = 12 * kCellUnits + kCellUnits / 2;
            w1.hp = 50;
            w1.alive = true;
            sim.units.push_back(w1);

            UnitState w2 = w1;
            w2.id = sim.nextUnitId++;
            w2.x = 9 * kCellUnits + kCellUnits / 2;
            sim.units.push_back(w2);

            const bool started =
                orderBuild(sim, coopContent, w1.id, fortId, 12, 12);
            for (int t = 0; t < 20; ++t) {
                stepSim(sim, coopContent);
                applyNewBuildings(sim, coopContent);
            }

            const int bldId =
                sim.buildings.empty() ? -1 : sim.buildings.back().id;
            const bool joined =
                bldId >= 0 && orderRepair(sim, coopContent, w2.id, bldId);

            for (int t = 0; t < 2000; ++t) {
                stepSim(sim, coopContent);
                applyNewBuildings(sim, coopContent);
            }

            const BuildingState* bAfter = sim.findBuilding(bldId);
            const UnitState* u1 = sim.findUnit(w1.id);
            const UnitState* u2 = sim.findUnit(w2.id);
            const int centerTile = coopContent.map.tile(12, 12) & 0x7F;

            check("совместная стройка: оба рабочих приняли приказ",
                  started && joined);
            check("совместная стройка: тайлы замка не откатились в стройплощадку",
                  bAfter && bAfter->buildProgress == 0 &&
                      centerTile == (fortTile & 0x7F) &&
                      u1 && u1->buildId < 0 && u1->action == UnitAction::Idle &&
                      u2 && u2->buildId < 0 && u2->action == UnitAction::Idle);

            // Сценарий Б: wFar идёт строить издали (buildId == -1), а в клетке
            // уже есть строящееся здание — дубликат BuildingState не создаётся.
            coopContent.map.tiles[5 * 24 + 7] = 7;
            UnitState wNear = w1;
            wNear.id = sim.nextUnitId++;
            wNear.x = 3 * kCellUnits + kCellUnits / 2;
            wNear.y = 5 * kCellUnits + kCellUnits / 2;
            sim.units.push_back(wNear);

            UnitState wFar = w1;
            wFar.id = sim.nextUnitId++;
            wFar.x = 18 * kCellUnits + kCellUnits / 2;
            wFar.y = 18 * kCellUnits + kCellUnits / 2;
            sim.units.push_back(wFar);

            const std::size_t bldCountBefore = sim.buildings.size();
            orderBuild(sim, coopContent, wFar.id, fortId, 5, 5);
            orderBuild(sim, coopContent, wNear.id, fortId, 5, 5);
            for (int t = 0; t < 2500; ++t) {
                stepSim(sim, coopContent);
                applyNewBuildings(sim, coopContent);
            }
            const UnitState* uFar = sim.findUnit(wFar.id);
            const int centerTileB = coopContent.map.tile(5, 5) & 0x7F;
            check("совместная стройка издали: дубликат здания не создан",
                  sim.buildings.size() == bldCountBefore + 1 &&
                      centerTileB == (fortTile & 0x7F) &&
                      uFar && uFar->buildId < 0 &&
                      uFar->action == UnitAction::Idle);
        }
    }

    // 45. Отмена стройки: 100% на досках, 80% на каркасе, рабочий свободен.
    {
        SimState sim = initSim(content, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        int fortId = -1;
        const BuildingInfo* fort = nullptr;
        for (const BuildingInfo& bi : content.rules.buildings)
            if (bi.key == "fort") {
                fortId = bi.id;
                fort = &bi;
                break;
            }
        if (fortId >= 0 && fort) {
            const int side = 0;
            const int total =
                (fort->buildTicks > 0 ? fort->buildTicks : 100) *
                kBuildTimeScale;

            BuildingState boards;
            boards.id = sim.nextBuildingId++;
            boards.type = fortId;
            boards.owner = side;
            boards.cx = 12;
            boards.cy = 12;
            boards.size = 3;
            boards.hp = fort->health;
            boards.buildProgress = total;
            boards.alive = true;
            sim.buildings.push_back(boards);

            UnitState worker;
            worker.id = sim.nextUnitId++;
            worker.type = 0;
            worker.owner = side;
            worker.alive = true;
            worker.buildId = boards.id;
            worker.buildType = fortId;
            worker.buildTicksLeft = total;
            sim.units.push_back(worker);

            const int moneyBefore = sim.pools[side].amount(
                side, content.resources.moneyIndex);
            const int woodBefore = sim.pools[side].amount(
                side, content.resources.woodIndex);
            check("отмена стройки: доски — принято",
                  cancelBuildingConstruction(sim, content, boards.id));
            const UnitState* released = sim.findUnit(worker.id);
            const bool markedCanceled =
                !sim.razedBuildings.empty() &&
                sim.razedBuildings.back().canceled;
            check("отмена стройки: доски — возврат 100% и рабочий свободен",
                  sim.pools[side].amount(side, content.resources.moneyIndex) ==
                          moneyBefore + fort->costMoney &&
                      sim.pools[side].amount(side, content.resources.woodIndex) ==
                          woodBefore + fort->costWood &&
                      released && released->buildId < 0 &&
                      released->action == UnitAction::Idle &&
                      markedCanceled);

            BuildingState frame;
            frame.id = sim.nextBuildingId++;
            frame.type = fortId;
            frame.owner = side;
            frame.cx = 5;
            frame.cy = 5;
            frame.size = 3;
            frame.hp = fort->health;
            frame.buildProgress = total / 4;
            frame.alive = true;
            sim.buildings.push_back(frame);

            const int moneyBefore80 = sim.pools[side].amount(
                side, content.resources.moneyIndex);
            const int woodBefore80 = sim.pools[side].amount(
                side, content.resources.woodIndex);
            check("отмена стройки: каркас — принято",
                  cancelBuildingConstruction(sim, content, frame.id));
            check("отмена стройки: каркас — возврат 80%",
                  sim.pools[side].amount(side, content.resources.moneyIndex) ==
                          moneyBefore80 + (fort->costMoney * 80) / 100 &&
                      sim.pools[side].amount(side, content.resources.woodIndex) ==
                          woodBefore80 + (fort->costWood * 80) / 100);
        }
    }

    // 46. Достраивание недостроенного здания рабочим с грузом через orderRepair:
    // груз откладывается на стройке, здание достраивается, груз сдаётся на склад.
    {
        Content resumeContent = content;
        resumeContent.map.width = 20;
        resumeContent.map.height = 20;
        resumeContent.map.tiles.assign(20 * 20, 1);

        int hutId = -1;
        const BuildingInfo* hut = nullptr;
        for (const BuildingInfo& bi : resumeContent.rules.buildings) {
            if (bi.key == "hut") {
                hutId = bi.id;
                hut = &bi;
                break;
            }
        }
        if (hutId >= 0 && hut) {
            SimState sim = initSim(resumeContent, simSeed);
            sim.units.clear();
            sim.buildings.clear();

            const int side = 0;
            const int moneyIdx = resumeContent.resources.moneyIndex;
            const int moneyBefore = sim.pools[side].amount(side, moneyIdx);

            // Склад для приёма золота после завершения достройки.
            BuildingState mainBld;
            mainBld.id = sim.nextBuildingId++;
            mainBld.type = 0;
            mainBld.owner = side;
            mainBld.cx = 4;
            mainBld.cy = 10;
            mainBld.size = 3;
            mainBld.hp = 200;
            mainBld.buildProgress = 0;
            mainBld.alive = true;
            sim.buildings.push_back(mainBld);

            // Недостроенная изба в (12, 10).
            BuildingState site;
            site.id = sim.nextBuildingId++;
            site.type = hutId;
            site.owner = side;
            site.cx = 12;
            site.cy = 10;
            site.size = 2;
            site.hp = hut->health;
            site.buildProgress = 30;
            site.alive = true;
            sim.buildings.push_back(site);

            // Крестьянин с мешком золота (тип 2).
            UnitState w;
            w.id = sim.nextUnitId++;
            w.baseType = 0;
            w.type = 2;
            w.owner = side;
            w.x = 10 * kCellUnits + kCellUnits / 2;
            w.y = 10 * kCellUnits + kCellUnits / 2;
            w.hp = 50;
            w.alive = true;
            w.carryKind = moneyIdx;
            w.carryAmount = 100;
            w.harvestMine = true;
            w.harvestPhase = 2;
            sim.units.push_back(w);

            std::string why;
            const bool ok =
                orderRepair(sim, resumeContent, w.id, site.id, &why);
            check("достройка с грузом: orderRepair принят", ok);

            for (int t = 0; t < 1500; ++t) {
                stepSim(sim, resumeContent);
                applyNewBuildings(sim, resumeContent);
                if (sim.pools[side].amount(side, moneyIdx) > moneyBefore) break;
            }

            const BuildingState* siteAfter = sim.findBuilding(site.id);
            const UnitState* wAfter = sim.findUnit(w.id);
            check("достройка с грузом: здание достроено и золото сдано",
                  siteAfter && siteAfter->buildProgress == 0 &&
                      sim.pools[side].amount(side, moneyIdx) ==
                          moneyBefore + 100 &&
                      wAfter && wAfter->type == 0 &&
                      wAfter->carryAmount == 0);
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
            check("отмена исследования: кнопка «Отмена» в 6-м слоте здания",
                  started && hasCancelBtn);

            const bool canceled = cancelResearch(sim, content, side, 0);
            const std::vector<CmdButton> cmdsAfter =
                buildCommands(sim, content, {}, bId, side);
            bool btnReEnabled = false;
            for (const CmdButton& cb : cmdsAfter) {
                if (cb.kind == CmdKind::Research && cb.arg == 0 && cb.enabled)
                    btnReEnabled = true;
            }
            check("отмена исследования: таймер сброшен, золото возвращено",
                  canceled && sim.researchTicks[side * 7 + 0] == 0 &&
                      sim.pools[side].amount(side, moneyIdx) == moneyBefore &&
                      btnReEnabled);
        }
    }

    // 48. Демо-битва: нет поражения, защитники и штурмующие кунги.
    {
        SimState demo = initSim(content, simSeed);
        demo.aiEnabled = 1;
        demo.aiAlert = 1;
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
        check("демо-битва: миссия не завершается поражением при playerSide=-1",
              demo.outcome == MissionOutcome::None);
        check("демо-битва: спавнятся защитники замка и штурмующие кунги",
              defenders == 10 && attackers == 10 && allAttackersAdvance);

        for (int t = 0; t < 300; ++t) stepSim(demo, content);
        int defendersAfter = 0;
        int attackersAfter = 0;
        for (const UnitState& u : demo.units) {
            if (!u.alive) continue;
            if (u.owner == 0) ++defendersAfter;
            if (u.owner == 1) ++attackersAfter;
        }
        check("демо-битва: лимит вялотекущей битвы соблюдён (<=10 и <=10)",
              defendersAfter <= 10 && attackersAfter <= 10);

        for (UnitState& u : demo.units)
            if (u.owner != 0) u.alive = false;
        demo.aiAlert = 0;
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
        check("демо-битва: защитники патрулируют вдоль стен замка",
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
            classSim.aiAlert = 1;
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
        check("демо-битва: классы людей из {3,4,5,6,8}, преобладают лучники/пехота",
              humTotal > 0 && humTypesValid &&
                  humBowOrMelee * 2 >= humTotal);
        check("демо-битва: классы кунгов из {12,13,14,15,17}, преобладают воины/стрелки",
              kungTotal > 0 && kungTypesValid &&
                  kungMeleeOrBow * 2 >= kungTotal);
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
        check("каталог: O(1)-поиск unit/byId возвращает исходные записи",
              rulesOk && catalogOk && buildingsOk &&
                  content.rules.unit(-1) == nullptr &&
                  content.catalog.byId(-1) == nullptr &&
                  content.rules.building(-1) == nullptr &&
                  content.rules.building(9999) == nullptr);
    }

    // 49б. Отсечение невыданных id и приоритет штурма здания.
    {
        SimState idSim = initSim(content, simSeed);
        check("sim: findUnit/findBuilding отсекают невыданные id",
              idSim.findUnit(-1) == nullptr &&
                  idSim.findUnit(idSim.nextUnitId + 100) == nullptr &&
                  idSim.findBuilding(-1) == nullptr &&
                  idSim.findBuilding(idSim.nextBuildingId + 100) == nullptr);

        SimState siegeSim = initSim(content, simSeed);
        siegeSim.aiEnabled = 1;
        siegeSim.playerSide = 0;
        siegeSim.units.clear();
        siegeSim.buildings.clear();

        BuildingState targetBld;
        targetBld.id = siegeSim.nextBuildingId++;
        targetBld.type = 0;
        targetBld.owner = 0;
        targetBld.cx = 15;
        targetBld.cy = 10;
        targetBld.size = 3;
        targetBld.hp = 200;
        targetBld.alive = true;
        siegeSim.buildings.push_back(targetBld);

        UnitState attacker;
        attacker.id = siegeSim.nextUnitId++;
        attacker.type = 13;
        attacker.owner = 1;
        attacker.x = 8 * kCellUnits + kCellUnits / 2;
        attacker.y = 10 * kCellUnits + kCellUnits / 2;
        attacker.hp = 100;
        attacker.alive = true;
        siegeSim.units.push_back(attacker);

        UnitState passerby;
        passerby.id = siegeSim.nextUnitId++;
        passerby.type = 0;
        passerby.owner = 0;
        passerby.x = 10 * kCellUnits + kCellUnits / 2;
        passerby.y = 11 * kCellUnits + kCellUnits / 2;
        passerby.hp = 50;
        passerby.alive = true;
        siegeSim.units.push_back(passerby);

        orderAttackBuilding(siegeSim, attacker.id, targetBld.id);
        for (int t = 0; t < 15; ++t) stepSim(siegeSim, content);
        const UnitState* attAfter = siegeSim.findUnit(attacker.id);
        check("ИИ: воин на штурме здания не срывается на рабочего",
              attAfter && attAfter->targetBuildingId == targetBld.id &&
                  attAfter->targetId < 0);
    }

    // 50. Гибель рабочего сбрасывает состояние стройки/добычи; viewport.
    {
        SimState ds = initSim(content, simSeed);
        ds.units.clear();
        UnitState w;
        w.id = ds.nextUnitId++;
        w.type = 0;
        w.owner = 0;
        w.x = 8 * kCellUnits + kCellUnits / 2;
        w.y = 10 * kCellUnits + kCellUnits / 2;
        w.hp = 1;
        w.alive = true;
        w.buildType = 5;
        w.buildId = 7;
        w.buildTicksLeft = 10;
        w.repairBuildingId = 8;
        w.harvestX = 9;
        const int wId = w.id;
        ds.units.push_back(w);
        UnitState killer;
        killer.id = ds.nextUnitId++;
        killer.type = 13;
        killer.owner = 1;
        killer.x = 8 * kCellUnits + kCellUnits / 2;
        killer.y = 9 * kCellUnits + kCellUnits / 2;
        killer.hp = 100;
        killer.alive = true;
        ds.units.push_back(killer);
        ds.rebuildOccupancy();
        orderAttack(ds, killer.id, wId);
        for (int t = 0; t < 100; ++t) {
            stepSim(ds, content);
            const UnitState* cur = ds.findUnit(wId);
            if (cur && !cur->alive) break;
        }
        const UnitState* dead = ds.findUnit(wId);
        check("смерть строителя: поля стройки и добычи сброшены",
              dead && !dead->alive && dead->buildId < 0 &&
                  dead->buildType < 0 && dead->repairBuildingId < 0 &&
                  dead->harvestX < 0 && !dead->inside);

        const SDL_FRect vp = gameViewportRect();
        check("hud: gameViewportRect согласован с панелью",
              vp.x == 0.0f && vp.y == 0.0f &&
                  vp.w == std::max(64.0f, panelFrame().x) &&
                  vp.h == std::max(64.0f,
                                   float(kHeight - gUi.bottom.height)));
    }

    // 51. Моды через AssetManifest: путь уровня и keys.json.
    {
        const std::string modsDir = "core_test_manifest_mods";
        const std::string modRoot = modsDir + "/mymod";
        const std::string modLevels = modRoot + "/levels";
        const std::string modData = modRoot + "/data";
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::u8path(modLevels), ec);
        std::filesystem::create_directories(
            std::filesystem::u8path(modData), ec);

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
        check("моды: levelPath находит уровень в моде",
              copied &&
                  resolved == modLevels + "/level_human_01.json");

        std::vector<LevelFile> scanned;
        const std::string scanErr = data::scanLevels(m, scanned);
        bool foundHuman1 = false;
        for (const LevelFile& lf : scanned)
            if (lf.campaign == "human" && lf.number == 1)
                foundHuman1 = true;
        check("моды: scanLevels читает уровни из мода",
              copied && scanErr.empty() && foundHuman1);

        const std::string keysPath =
            resolveRelativeAsset(m, "data/keys.json");
        KeyConfig kc = defaultKeys();
        std::vector<std::string> warns;
        const std::string kErr = loadKeys(keysPath, kc, &warns);
        check("моды: keys.json из мода переопределил stop",
              keysPath == modData + "/keys.json" && kErr.empty() &&
                  kc.stop.matches(SDL_SCANCODE_K));
        std::filesystem::remove_all(std::filesystem::u8path(modsDir), ec);
    }

    // 52. Клик по ресурсу рабочим с грузом сохраняет груз.
    {
        SimState sim = initSim(content, simSeed);
        const int moneyIdx = content.resources.moneyIndex;
        const int moneyBefore = sim.pools[0].amount(0, moneyIdx);
        int workerId = -1;
        for (UnitState& u : sim.units) {
            if (!u.alive || u.owner != 0) continue;
            const UnitSprite* sp = content.catalog.byId(u.type);
            if (sp && sp->role == "worker") {
                workerId = u.id;
                u.baseType = u.type;
                u.type = 2;
                u.carryKind = moneyIdx;
                u.carryAmount = 100;
                u.harvestMine = true;
                u.harvestPhase = 2;
                break;
            }
        }
        if (workerId >= 0 &&
            orderHarvest(sim, content, workerId, false)) {
            const UnitState* wu = sim.findUnit(workerId);
            const bool keptCargo = wu && wu->carryAmount == 100 &&
                                   wu->harvestPhase == 2 &&
                                   !wu->harvestMine;
            for (int t = 0; t < 1500; ++t) {
                stepSim(sim, content);
                if (sim.pools[0].amount(0, moneyIdx) > moneyBefore) break;
            }
            check("добыча: клик по лесу с золотом сначала сдаёт груз",
                  keptCargo &&
                      sim.pools[0].amount(0, moneyIdx) ==
                          moneyBefore + 100);
        }
    }

    // 53. Скорости HvTHs/HvTDs/HvThor: орто, диагональ и неконные юниты.
    {
        Content spdContent = content;
        spdContent.map.width = 16;
        spdContent.map.height = 16;
        spdContent.map.tiles.assign(16 * 16, 1);

        SimState sim = initSim(spdContent, simSeed);
        sim.units.clear();
        sim.buildings.clear();

        auto makeUnit = [&](int type, int owner) {
            UnitState u;
            u.id = sim.nextUnitId++;
            u.type = type;
            u.owner = owner;
            u.alive = true;
            return u;
        };

        UnitState knight = makeUnit(8, 0);
        UnitState grunver = makeUnit(17, 1);
        UnitState worker = makeUnit(0, 0);
        UnitState kungWar = makeUnit(13, 1);
        UnitState spider = makeUnit(18, 1);
        UnitState scorpion = makeUnit(20, 1);
        UnitState demon = makeUnit(25, 1);
        UnitState wallEater = makeUnit(26, 1);
        UnitState catapult = makeUnit(7, 0);
        UnitState star = makeUnit(21, 1);

        const int expKnightOrtho[4] = {2, 3, 3, 4};
        const int expKnightDiag[4] = {2, 2, 3, 4};
        const int expGrunverOrtho[4] = {3, 3, 3, 4};
        const int expGrunverDiag[4] = {2, 2, 3, 4};

        bool cavalryOk = true;
        bool nonCavalryOk = true;
        for (int lvl = 0; lvl <= 3; ++lvl) {
            sim.research[0].horse = lvl;
            sim.research[1].horse = lvl;
            if (effectiveSpeed(sim, spdContent, knight) !=
                    expKnightOrtho[lvl] ||
                effectiveDiagSpeed(sim, spdContent, knight) !=
                    expKnightDiag[lvl] ||
                effectiveSpeed(sim, spdContent, grunver) !=
                    expGrunverOrtho[lvl] ||
                effectiveDiagSpeed(sim, spdContent, grunver) !=
                    expGrunverDiag[lvl]) {
                cavalryOk = false;
            }
            for (const UnitState& fast : {spider, scorpion, demon, wallEater}) {
                if (effectiveSpeed(sim, spdContent, fast) != 3 ||
                    effectiveDiagSpeed(sim, spdContent, fast) != 2)
                    nonCavalryOk = false;
            }
            for (const UnitState& foot : {worker, kungWar}) {
                if (effectiveSpeed(sim, spdContent, foot) != 2 ||
                    effectiveDiagSpeed(sim, spdContent, foot) != 2)
                    nonCavalryOk = false;
            }
            for (const UnitState& slow : {catapult, star}) {
                if (effectiveSpeed(sim, spdContent, slow) != 1 ||
                    effectiveDiagSpeed(sim, spdContent, slow) != 1)
                    nonCavalryOk = false;
            }
        }
        check("скорость: HvThor для всадника (8) и грюнвера (17)",
              cavalryOk);
        check("скорость: быстрые 3/2, пехота 2/2 и медленные 1/1",
              nonCavalryOk);

        auto checkStepPx = [&](UnitState& proto, int horseLvl,
                               int expOrtho, int expDiag) {
            sim.units.clear();
            sim.rebuildOccupancy();
            sim.research[proto.owner & 1].horse = horseLvl;
            proto.x = 4 * kCellUnits + kCellUnits / 2;
            proto.y = 4 * kCellUnits + kCellUnits / 2;
            proto.action = UnitAction::Idle;
            sim.units.push_back(proto);
            sim.rebuildOccupancy();

            const int startX = sim.units[0].x;
            orderMove(sim, proto.id, 6, 4);
            stepSim(sim, spdContent);
            const bool orthoOk =
                (sim.units[0].x - startX == expOrtho * kSubPixel);

            sim.units[0].x = 4 * kCellUnits + kCellUnits / 2;
            sim.units[0].y = 4 * kCellUnits + kCellUnits / 2;
            sim.units[0].action = UnitAction::Idle;
            sim.rebuildOccupancy();
            const int diagStartX = sim.units[0].x;
            const int diagStartY = sim.units[0].y;
            orderMove(sim, proto.id, 6, 6);
            stepSim(sim, spdContent);
            const bool diagOk =
                (sim.units[0].x - diagStartX == expDiag * kSubPixel) &&
                (sim.units[0].y - diagStartY == expDiag * kSubPixel);
            return orthoOk && diagOk;
        };

        check("скорость: грюнвер (horse=2) 3 px прямо и 3 px по диагонали",
              checkStepPx(grunver, 2, 3, 3));
        check("скорость: паук (18, horse=3) 3 px прямо и 2 px по диагонали",
              checkStepPx(spider, 3, 3, 2));
    }

    // 54. Полнота кадров направлений и равномерность шага анимации.
    {
        bool framesOk = true;
        for (const UnitSprite& sp : content.catalog.units) {
            if (sp.directions < 8) continue;
            if (sp.frames < sp.directions * sp.steps) {
                framesOk = false;
                break;
            }
            for (int dir = 0; dir < 8; ++dir) {
                const int f0 = unitFrameIndex(sp, dir, 0, false);
                const int f1 = unitFrameIndex(sp, dir, 1, false);
                if (f0 != dir * sp.steps || f1 != dir * sp.steps + 1 ||
                    f0 >= sp.frames || f1 >= sp.frames) {
                    framesOk = false;
                }
            }
        }
        check("спрайты: у 8-направленных юнитов есть все 16 кадров",
              framesOk);

        bool animCycleOk = true;
        for (int typeId : {8, 17, 18, 25, 26}) {
            const UnitSprite* sp = content.catalog.byId(typeId);
            if (!sp || sp->steps < 2 || sp->stepTicks <= 0) {
                animCycleOk = false;
                continue;
            }
            int seen0 = 0;
            int seen1 = 0;
            const int fullCycle = sp->stepTicks * sp->steps;
            for (int t = 0; t < fullCycle; ++t) {
                const int step = (t / sp->stepTicks) % sp->steps;
                if (step == 0) ++seen0;
                else if (step == 1) ++seen1;
            }
            if (seen0 != sp->stepTicks || seen1 != sp->stepTicks)
                animCycleOk = false;
            const int rightF0 = unitFrameIndex(*sp, 2, 0, false);
            const int rightF1 = unitFrameIndex(*sp, 2, 1, false);
            if (rightF0 == rightF1 || rightF0 != 4 || rightF1 != 5)
                animCycleOk = false;
        }
        check("анимация: шаги конников и быстрых существ чередуются",
              animCycleOk);
    }

    // 55. Приказ «Идти» не срывается в контратаку при ударе в спину.
    {
        SimState fleeSim = initSim(content, simSeed);
        fleeSim.units.clear();
        UnitState runner;
        runner.id = fleeSim.nextUnitId++;
        runner.type = 13;
        runner.owner = fleeSim.playerSide;
        runner.x = 12 * kCellUnits + kCellUnits / 2;
        runner.y = 10 * kCellUnits + kCellUnits / 2;
        runner.hp = 200;
        runner.alive = true;
        runner.stance = UnitStance::MoveOnly;
        const int runnerId = runner.id;
        UnitState chaser;
        chaser.id = fleeSim.nextUnitId++;
        chaser.type = 4;
        chaser.owner = (fleeSim.playerSide == 0) ? 1 : 0;
        chaser.x = 11 * kCellUnits + kCellUnits / 2;
        chaser.y = 10 * kCellUnits + kCellUnits / 2;
        chaser.hp = 200;
        chaser.alive = true;
        fleeSim.units.push_back(runner);
        fleeSim.units.push_back(chaser);
        fleeSim.rebuildOccupancy();

        orderMove(fleeSim, runnerId, 18, 10);
        orderAttack(fleeSim, chaser.id, runnerId);
        bool turnedBack = false;
        for (int t = 0; t < 40; ++t) {
            stepSim(fleeSim, content);
            const UnitState* r = fleeSim.findUnit(runnerId);
            if (r && (r->targetId >= 0 || r->retaliateId >= 0))
                turnedBack = true;
        }
        const UnitState* rEnd = fleeSim.findUnit(runnerId);
        check("режим «Идти»: воин не срывается в контратаку",
              !turnedBack && rEnd && rEnd->alive &&
                  (rEnd->x / kCellUnits) >= 16);
    }

    // 56. Стойки: MoveOnly снимается после прибытия, Hold не преследует.
    {
        SimState st = initSim(content, simSeed);
        st.units.clear();
        UnitState runner;
        runner.id = st.nextUnitId++;
        runner.type = 13;
        runner.owner = st.playerSide;
        runner.x = 12 * kCellUnits + kCellUnits / 2;
        runner.y = 10 * kCellUnits + kCellUnits / 2;
        runner.hp = 200;
        runner.alive = true;
        runner.stance = UnitStance::MoveOnly;
        runner.revertMoveOnlyOnArrive = true;
        st.units.push_back(runner);
        st.rebuildOccupancy();
        orderMove(st, runner.id, 14, 10);
        for (int t = 0; t < 120; ++t) stepSim(st, content);
        const UnitState* r = st.findUnit(runner.id);
        check("стойка: MoveOnly снят после прибытия",
              r && r->alive && r->stance == UnitStance::Normal &&
                  (r->x / kCellUnits) >= 14);

        SimState hs = initSim(content, simSeed);
        hs.units.clear();
        hs.aiEnabled = 0;
        UnitState sword;
        sword.id = hs.nextUnitId++;
        sword.type = 4;
        sword.owner = hs.playerSide;
        sword.x = 10 * kCellUnits + kCellUnits / 2;
        sword.y = 10 * kCellUnits + kCellUnits / 2;
        sword.hp = 200;
        sword.alive = true;
        sword.stance = UnitStance::Hold;
        const int swordId = sword.id;
        UnitState archer;
        archer.id = hs.nextUnitId++;
        archer.type = 3;
        archer.owner = (hs.playerSide == 0) ? 1 : 0;
        archer.x = 14 * kCellUnits + kCellUnits / 2;
        archer.y = 10 * kCellUnits + kCellUnits / 2;
        archer.hp = 100;
        archer.alive = true;
        hs.units.push_back(sword);
        hs.units.push_back(archer);
        hs.rebuildOccupancy();
        for (int t = 0; t < 25; ++t) stepSim(hs, content);
        const UnitState* held = hs.findUnit(swordId);
        const bool stayed = held && held->alive &&
                            (held->x / kCellUnits) == 10 &&
                            held->targetId < 0;
        if (UnitState* a = hs.findUnit(archer.id)) {
            a->x = 11 * kCellUnits + kCellUnits / 2;
            a->y = 10 * kCellUnits + kCellUnits / 2;
        }
        hs.rebuildOccupancy();
        for (int t = 0; t < 25; ++t) stepSim(hs, content);
        held = hs.findUnit(swordId);
        check("стойка: Hold не преследует, но бьёт в упор",
              stayed && held && held->targetId >= 0);
    }

    // 57. Отладка: при godMode юниты игрока не получают урон.
    {
        SimState gs = initSim(content, simSeed);
        gs.godMode = true;
        int playerUnitId = -1;
        int hpBefore = 0;
        for (const UnitState& u : gs.units) {
            if (u.alive && u.owner == gs.playerSide) {
                playerUnitId = u.id;
                hpBefore = u.hp;
                break;
            }
        }
        if (playerUnitId >= 0) {
            UnitState* pu = gs.findUnit(playerUnitId);
            damageUnit(gs, *pu, 100, -1, false);
            check("отладка: при godMode юнит игрока не получает урон",
                  pu->alive && pu->hp == hpBefore);
        }
    }

    // 58. Погоня: мечник не телепортируется и не превышает скорость.
    {
        SimState chase = initSim(content, simSeed);
        chase.units.clear();
        chase.aiEnabled = 0;

        UnitState grun;
        grun.id = chase.nextUnitId++;
        grun.type = 17;
        grun.owner = chase.playerSide;
        grun.x = 12 * kCellUnits + kCellUnits / 2;
        grun.y = 10 * kCellUnits + kCellUnits / 2;
        grun.hp = 200;
        grun.alive = true;
        grun.stance = UnitStance::MoveOnly;

        UnitState sword;
        sword.id = chase.nextUnitId++;
        sword.type = 4;
        sword.owner = (chase.playerSide == 0) ? 1 : 0;
        sword.x = 11 * kCellUnits + kCellUnits / 2;
        sword.y = 10 * kCellUnits + kCellUnits / 2;
        sword.hp = 200;
        sword.alive = true;

        chase.units.push_back(grun);
        chase.units.push_back(sword);
        chase.rebuildOccupancy();

        orderMove(chase, grun.id, 22, 10);
        orderAttack(chase, sword.id, grun.id);

        int maxSwordStep = 0;
        for (int t = 0; t < 40; ++t) {
            const UnitState* sBefore = chase.findUnit(sword.id);
            const int bx = sBefore->x;
            const int by = sBefore->y;
            stepSim(chase, content);
            const UnitState* sAfter = chase.findUnit(sword.id);
            const int stepDist =
                std::max(std::abs(sAfter->x - bx), std::abs(sAfter->y - by));
            if (stepDist > maxSwordStep) maxSwordStep = stepDist;
        }
        const UnitState* gEnd = chase.findUnit(grun.id);
        const UnitState* sEnd = chase.findUnit(sword.id);
        check("погоня: мечник не делает скачков выше скорости",
              maxSwordStep <= 2 * kSubPixel && gEnd && sEnd &&
                  (gEnd->x - sEnd->x) > 2 * kCellUnits);
    }

    // 59. Нейтральный воин присоединяется к игроку при приближении.
    {
        SimState rescue = initSim(content, simSeed);
        rescue.aiEnabled = 1;
        rescue.playerSide = 1;
        rescue.units.clear();

        UnitState hero;
        hero.id = rescue.nextUnitId++;
        hero.type = 13;
        hero.owner = 1;
        hero.x = 10 * kCellUnits + kCellUnits / 2;
        hero.y = 10 * kCellUnits + kCellUnits / 2;
        hero.hp = 100;
        hero.alive = true;

        UnitState captive;
        captive.id = rescue.nextUnitId++;
        captive.type = 12;
        captive.owner = 2;
        captive.x = 12 * kCellUnits + kCellUnits / 2;
        captive.y = 10 * kCellUnits + kCellUnits / 2;
        captive.hp = 100;
        captive.alive = true;

        rescue.units.push_back(hero);
        rescue.units.push_back(captive);
        rescue.rebuildOccupancy();

        stepSim(rescue, content);
        const UnitState* joined = rescue.findUnit(captive.id);
        check("нейтральный воин (owner=2) переходит к игроку",
              joined && joined->alive && joined->owner == 1 &&
                  joined->targetId < 0 && rescue.led[4] > 0 &&
                  rescue.ledX[4] == 12 && rescue.ledY[4] == 10 &&
                  !rescue.soundEvents.empty());
    }

    // 60. Путевые точки: последовательное прохождение цепочки.
    {
        Content wpContent = content;
        wpContent.map.width = 24;
        wpContent.map.height = 24;
        wpContent.map.tiles.assign(24 * 24, 1);
        wpContent.map.units.clear();
        wpContent.buildings.clear();

        SimState wpSim = initSim(wpContent, simSeed);
        wpSim.units.clear();
        wpSim.aiEnabled = 0;

        UnitState scout;
        scout.id = wpSim.nextUnitId++;
        scout.type = 4;
        scout.owner = wpSim.playerSide;
        scout.x = 6 * kCellUnits + kCellUnits / 2;
        scout.y = 6 * kCellUnits + kCellUnits / 2;
        scout.hp = 100;
        scout.alive = true;
        wpSim.units.push_back(scout);
        wpSim.rebuildOccupancy();

        orderMove(wpSim, scout.id, 10, 6);
        wpSim.findUnit(scout.id)->waypoints = {{10, 10}, {14, 10}};
        for (int t = 0; t < 400; ++t) stepSim(wpSim, wpContent);
        const UnitState* endU = wpSim.findUnit(scout.id);
        check("путевые точки: юнит прошёл всю цепочку",
              endU && endU->alive && endU->waypoints.empty() &&
                  (endU->x / kCellUnits) == 14 &&
                  (endU->y / kCellUnits) == 10);
    }

    std::printf("итог: %s\n", fails == 0 ? "аудит ядра пройден" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
