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
#include "core/terrain.h"
#include "core/tile_rects.h"
#include "data/level_json.h"
#include "game/state.h"
#include "core/sim_ai.h"
#include "render/world_view.h"
#include "core/unit_menu.h"
#include "ui/hud.h"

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

    // 3в3. Экономика/горение: рубка 240 тиков, повреждённое здание теряет HP.
    {
        check("экономика: рубка 240 тиков",
              content.resources.chopTicks == 240);
        SimState fire = initSim(content, simSeed);
        int buildingId = -1;
        int maxHp = 0;
        for (BuildingState& b : fire.buildings) {
            const BuildingInfo* info = content.rules.building(b.type);
            if (!b.alive || !info || info->key == "mine") continue;
            if (b.owner != content.mission.human) continue;
            b.hp = info->health / 2;
            maxHp = info->health;
            buildingId = b.id;
            break;
        }
        check("горение: есть здание игрока", buildingId >= 0);
        if (buildingId >= 0) {
            for (int i = 0; i < 16; ++i) stepSim(fire, content);
            for (const BuildingState& b : fire.buildings)
                if (b.id == buildingId)
                    check("горение: HP ниже 75% падает", b.hp < maxHp / 2);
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

    // 5. Занятое здание: на панели только «Отмена» в шестом слоте.
    {
        SimState sim = initSim(content, simSeed);
        int buildingId = -1;
        for (BuildingState& b : sim.buildings) {
            if (!b.alive || b.owner != content.mission.human || b.type < 0)
                continue;
            b.produceType = 0;   // здание что-то производит
            buildingId = b.id;
            break;
        }
        check("панель: есть занятое здание", buildingId >= 0);
        if (buildingId >= 0) {
            const std::vector<CmdButton> cmds =
                buildCommands(sim, content, {}, buildingId,
                              content.mission.human);
            check("панель: ровно 6 слотов", cmds.size() == 6);
            check("панель: 6-й слот — отмена",
                  cmds.size() == 6 && cmds.back().kind == CmdKind::Cancel);
            bool emptyFirst = true;
            for (std::size_t i = 0; i + 1 < cmds.size(); ++i)
                if (cmds[i].kind != CmdKind::None) emptyFirst = false;
            check("панель: первые 5 слотов пусты", emptyFirst);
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
    }

    std::printf("итог: %s\n", fails == 0 ? "аудит ядра пройден" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
