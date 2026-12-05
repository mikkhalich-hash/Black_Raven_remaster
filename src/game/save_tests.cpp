// game/save_tests — проверка сохранения/загрузки JSON и CRC32.
#include "game/save_tests.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "core/file_io.h"
#include "core/sim.h"
#include "data/savegame.h"

namespace br {

namespace {

std::string readFile(const std::string& path) {
    std::FILE* f = openFileUtf8(path, "rb");
    if (!f) return {};
    std::string text;
    char buf[4096];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return text;
}

bool writeFile(const std::string& path, const std::string& text) {
    std::FILE* f = openFileUtf8(path, "wb");
    if (!f) return false;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    return true;
}

}  // namespace

int runSaveTests(Content& content, std::uint32_t simSeed) {
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    check("CRC32 эталона", data::crc32("123456789") == 0xCBF43926u);

    SimState sim = initSim(content, simSeed);
    sim.pools[0].add(0, content.resources.indexOfRole("money"), 1234);
    // Добавим очередь найма, чтобы проверить сериализацию вектора.
    for (BuildingState& b : sim.buildings)
        if (b.owner == 0 && b.type >= 0) {
            b.queue = {0, 4, 0};
            break;
        }
    for (int t = 0; t < 300; ++t) stepSim(sim, content);

    // Поля, добавленные после первого релиза: должны пережить сохранение.
    if (!sim.units.empty()) {
        sim.units.front().aiRole = AiRole::Miner;
        sim.units.front().homeX = 3;
        sim.units.front().homeY = 4;
        sim.units.front().repairBuildingId = 7;
        sim.units.front().stashedCarryType = 1;
        sim.units.front().stashedCarryKind = 1;
        sim.units.front().stashedCarryAmount = 100;
        sim.units.front().stashedHarvestX = 14;
        sim.units.front().stashedHarvestY = 15;
        sim.units.front().stashedHarvestOriginX = 16;
        sim.units.front().stashedHarvestOriginY = 17;
        sim.units.front().stashedHarvestMine = false;
    }
    // Разрушенное здание, ещё не применённое к карте.
    {
        BuildingState razed;
        razed.id = 999;
        razed.type = 0;
        razed.owner = 0;
        razed.cx = 20;
        razed.cy = 21;
        razed.size = 3;
        razed.hp = 0;
        razed.alive = false;
        sim.razedBuildings.push_back(razed);
    }
    sim.aiRallyX = 12;
    sim.aiRallyY = 13;
    sim.aiWaveRemaining = 2;
    sim.aiWaveUnitType = 13;
    sim.aiTargetUnitId = 5;
    sim.aiTargetBuildingId = 6;
    sim.waveActivated = true;
    sim.waveActivationOffset = 32;
    sim.timedAssault = true;
    sim.bossPatched = true;
    sim.caveHeroSeen = true;
    sim.aiDifficult = 1;
    sim.aiUpgradeCounter = 41;
    {
        SpellField f;
        f.spell = 14;
        f.x = 10;
        f.y = 11;
        f.drops = 6;
        f.vx = -1;
        f.vy = 1;
        sim.spellFields.push_back(f);
    }

    const std::string path = "save_test.json";
    std::string err = data::saveGame(sim, content, path);
    check("сохранение", err.empty());
    if (!err.empty()) {
        std::printf("  %s\n", err.c_str());
        return 1;
    }
    check("файл создан", !readFile(path).empty());

    Content copy = content;
    SimState loaded;
    err = data::loadGame(loaded, copy, path);
    check("загрузка", err.empty());
    if (!err.empty()) {
        std::printf("  %s\n", err.c_str());
        return 1;
    }
    check("tick совпал", loaded.tick == sim.tick);
    check("rng совпал", loaded.rng == sim.rng);
    check("юниты совпали", loaded.units.size() == sim.units.size());
    check("здания совпали", loaded.buildings.size() == sim.buildings.size());
    check("снапшот совпал", dumpSim(loaded) == dumpSim(sim));
    check("ресурсы совпали",
          loaded.pools[0].amount(0, content.resources.indexOfRole("money")) ==
              sim.pools[0].amount(0, content.resources.indexOfRole("money")));
    if (!loaded.units.empty()) {
        check("AI-роль юнита сохранена",
              loaded.units.front().aiRole == AiRole::Miner);
        check("дом и ремонт юнита сохранены",
              loaded.units.front().homeX == 3 &&
                  loaded.units.front().homeY == 4 &&
                  loaded.units.front().repairBuildingId == 7);
        check("отложенный груз рабочего сохранён",
              loaded.units.front().stashedCarryType == 1 &&
                  loaded.units.front().stashedCarryKind == 1 &&
                  loaded.units.front().stashedCarryAmount == 100 &&
                  loaded.units.front().stashedHarvestX == 14 &&
                  loaded.units.front().stashedHarvestY == 15 &&
                  loaded.units.front().stashedHarvestOriginX == 16 &&
                  loaded.units.front().stashedHarvestOriginY == 17 &&
                  !loaded.units.front().stashedHarvestMine);
    }
    check("очередь разрушенных зданий сохранена",
          loaded.razedBuildings.size() == 1 &&
              loaded.razedBuildings.front().id == 999 &&
              loaded.razedBuildings.front().cx == 20 &&
              loaded.razedBuildings.front().cy == 21);
    check("планировщик ИИ сохранён",
          loaded.aiRallyX == 12 && loaded.aiRallyY == 13 &&
              loaded.aiWaveRemaining == 2 && loaded.aiWaveUnitType == 13 &&
              loaded.aiTargetUnitId == 5 && loaded.aiTargetBuildingId == 6);
    check("флаги миссий сохранены",
          loaded.waveActivated && loaded.waveActivationOffset == 32 &&
              loaded.timedAssault && loaded.bossPatched &&
              loaded.caveHeroSeen);
    check("сложность и счётчик апгрейдов ИИ сохранены",
          loaded.aiDifficult == 1 && loaded.aiUpgradeCounter == 41);
    check("смерч сохранён",
          loaded.spellFields.size() == 1 &&
              loaded.spellFields[0].drops == 6 &&
              loaded.spellFields[0].vx == -1 &&
              loaded.spellFields[0].vy == 1);
    if (!loaded.buildings.empty()) {
        const BuildingState& b = loaded.buildings.front();
        check("клетка здания заблокирована",
              !loaded.grid.free(b.cx, b.cy));
    }

    // Продолжение боя должно идти одинаково.
    for (int t = 0; t < 200; ++t) {
        stepSim(sim, content);
        stepSim(loaded, copy);
    }
    check("прогон после загрузки совпал", dumpSim(loaded) == dumpSim(sim));

    // Повреждение CRC обязано отловиться.
    std::string text = readFile(path);
    const std::size_t pos = text.find("\"crc\": ");
    if (pos != std::string::npos) {
        const std::size_t end = text.find(',', pos);
        if (end != std::string::npos)
            text.replace(pos, end - pos, "\"crc\": 0");
        writeFile(path, text);
        SimState broken;
        Content brokenContent = content;
        const std::string crcErr = data::loadGame(broken, brokenContent, path);
        check("повреждённый файл отвергнут", !crcErr.empty());
    }
    std::remove(path.c_str());

    std::printf("итог: %s\n", fails == 0 ? "сейвы работают" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
