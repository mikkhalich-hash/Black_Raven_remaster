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
        sim.units.front().mineEnterX = 11;
        sim.units.front().mineEnterY = 12;
        sim.units.front().invulnTicks = 85;
        sim.units.front().auraTicks = 42;
        sim.units.front().auraOwner = 0;
        sim.units.front().summoned = true;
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
    {
        ShotEffect shot;
        shot.sprite = 0;
        shot.x0 = 10 * kCellUnits;
        shot.y0 = 10 * kCellUnits;
        shot.x1 = 15 * kCellUnits;
        shot.y1 = 10 * kCellUnits;
        shot.ticks = 2;
        shot.duration = 9;
        shot.impactUnit = true;
        shot.targetUnitId = 42;
        shot.impactForce = 12;
        sim.effects.push_back(shot);
    }

    // Готовим туман войны и открываем дальнюю точку.
    FogState fog;
    initFog(fog, int(content.map.width), int(content.map.height));
    updateFog(fog, sim, content.rules, sim.playerSide);
    const int testFogX = std::min(45, int(content.map.width) - 2);
    const int testFogY = std::min(46, int(content.map.height) - 2);
    fogReveal(fog, testFogX, testFogY, 2);

    // Контрольные группы: живые юниты + заведомо несуществующий id.
    std::vector<int> groups[10];
    int aliveId1 = -1;
    int aliveId2 = -1;
    for (const UnitState& u : sim.units) {
        if (!u.alive) continue;
        if (aliveId1 < 0) aliveId1 = u.id;
        else if (aliveId2 < 0) {
            aliveId2 = u.id;
            break;
        }
    }
    if (aliveId1 >= 0) groups[0] = {aliveId1, 999999};
    if (aliveId2 >= 0) groups[9] = {aliveId2};

    const std::string path = "save_test.json";
    std::string err = data::saveGame(sim, content, path, &fog, groups);
    check("сохранение", err.empty());
    if (!err.empty()) {
        std::printf("  %s\n", err.c_str());
        return 1;
    }
    check("файл создан", !readFile(path).empty());

    Content copy = content;
    SimState loaded;
    FogState loadedFog;
    std::vector<int> loadedGroups[10];
    err = data::loadGame(loaded, copy, path, &loadedFog, loadedGroups);
    check("загрузка", err.empty());
    if (!err.empty()) {
        std::printf("  %s\n", err.c_str());
        return 1;
    }
    check("туман войны: разведанная область восстановлена",
          fogSeen(loadedFog, testFogX, testFogY) &&
              !fogVisible(loadedFog, testFogX, testFogY));
    check("контрольные группы восстановлены без мёртвых id",
          (aliveId1 < 0 ||
           (loadedGroups[0].size() == 1 &&
            loadedGroups[0][0] == aliveId1)) &&
              (aliveId2 < 0 ||
               (loadedGroups[9].size() == 1 &&
                loadedGroups[9][0] == aliveId2)));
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
                  loaded.units.front().repairBuildingId == 7 &&
                  loaded.units.front().mineEnterX == 11 &&
                  loaded.units.front().mineEnterY == 12);
        check("баффы и статус призыва юнита сохранены",
              loaded.units.front().invulnTicks == 85 &&
                  loaded.units.front().auraTicks == 42 &&
                  loaded.units.front().auraOwner == 0 &&
                  loaded.units.front().summoned);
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
    check("летящие снаряды сохранены",
          loaded.effects.size() == 1 &&
              loaded.effects.front().targetUnitId == 42 &&
              loaded.effects.front().duration == 9 &&
              loaded.effects.front().impactForce == 12);
    check("метаданные уровня сохранены",
          copy.levelFile.mapType == content.levelFile.mapType &&
              copy.levelFile.number == content.levelFile.number &&
              copy.levelFile.end == content.levelFile.end &&
              copy.levelFile.campaign == content.levelFile.campaign);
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

    // Ротация двух быстрых слотов и реестр 8 основных слотов.
    {
        std::remove("quicksave_1.json");
        std::remove("quicksave_2.json");
        std::remove("quicksave_meta.json");

        SimState qSim = initSim(content, simSeed);
        qSim.tick = 100;
        std::string used1;
        check("быстрый сейв 1 -> quicksave_1.json",
              data::quickSaveRotate(qSim, content, nullptr, nullptr, &used1)
                      .empty() &&
                  used1 == "quicksave_1.json");

        qSim.tick = 250;
        std::string used2;
        check("быстрый сейв 2 -> quicksave_2.json",
              data::quickSaveRotate(qSim, content, nullptr, nullptr, &used2)
                      .empty() &&
                  used2 == "quicksave_2.json");

        SimState qLoaded;
        Content qCopy = content;
        std::string loadedPath;
        check("быстрая загрузка выбирает последний слот",
              data::quickLoadLatest(qLoaded, qCopy, nullptr, nullptr,
                                    &loadedPath)
                      .empty() &&
                  loadedPath == "quicksave_2.json" && qLoaded.tick == 250);

        qSim.tick = 400;
        std::string used3;
        check("быстрый сейв 3 по кругу -> quicksave_1.json",
              data::quickSaveRotate(qSim, content, nullptr, nullptr, &used3)
                      .empty() &&
                  used3 == "quicksave_1.json");

        const std::vector<data::SaveSlotInfo> slots = data::listSaveSlots();
        check("реестр содержит 2 быстрых + 8 основных слотов",
              slots.size() == 10 &&
                  data::mainSavePath(0) == "save_slot1.json" &&
                  data::mainSavePath(7) == "save_slot8.json");

        std::remove("quicksave_1.json");
        std::remove("quicksave_2.json");
        std::remove("quicksave_meta.json");
    }

    std::printf("итог: %s\n", fails == 0 ? "сейвы работают" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
