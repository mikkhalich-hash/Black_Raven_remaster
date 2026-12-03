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

    std::printf("итог: %s\n", fails == 0 ? "аудит ядра пройден" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
