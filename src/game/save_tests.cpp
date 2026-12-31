// game/save_tests — проверка сохранения/загрузки JSON и CRC32.
#include "game/save_tests.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "core/file_io.h"
#include "core/group.h"
#include "core/json.h"
#include "core/sim.h"
#include "data/savegame.h"
#include "data/level_json.h"
#include "game/core_tests_internal.h"
#include "game/test_temp.h"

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
    TestTempWorkingDir tempCwd("save");
    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    check("CRC32 эталона", data::crc32("123456789") == 0xCBF43926u);

    SimState sim = initSim(content, simSeed);
    sim.pools[0].add(0, content.resources.indexOfRole("money"), 1234);
    // Своя зона и свой триггер: проверяем, что в сейв уходят определения,
    // а не только флаги срабатывания.
    {
        Zone zone;
        zone.id = 99;
        zone.name = "тест-зона";
        zone.x = 2;
        zone.y = 3;
        zone.w = 4;
        zone.h = 5;
        zone.side = 1;
        sim.zones.push_back(zone);
        Trigger trig;
        trig.id = 77;
        trig.name = "тест-триггер";
        trig.when = TriggerWhen::Time;
        trig.zone = 99;
        trig.side = 0;
        trig.count = 2;
        trig.ticks = 1234;   // заведомо позже прогона: не сработает
        trig.then = TriggerThen::Message;
        trig.text = "привет";
        trig.fired = true;
        sim.triggers.push_back(trig);
    }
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
        sim.units.front().groupMove = true;
        sim.units.front().squadId = 5;
        sim.units.front().groupOrderWait = 42;
        sim.units.front().groupOrderWaitX = 13;
        sim.units.front().groupOrderWaitY = 14;
        sim.units.front().groupOrderWaiting = true;
        sim.units.front().queuedMove = true;
        sim.units.front().pendingSpellId = 14;
        sim.units.front().pendingSpellTargetId = 42;
        sim.units.front().pendingSpellX = 17;
        sim.units.front().pendingSpellY = 18;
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
    sim.ai[sim.aiSide()].rallyX = 12;
    sim.ai[sim.aiSide()].rallyY = 13;
    sim.ai[sim.aiSide()].waveRemaining = 2;
    sim.ai[sim.aiSide()].waveUnitType = 13;
    sim.ai[sim.aiSide()].waveAwaitingPromotion = true;
    sim.ai[sim.aiSide()].targetUnitId = 5;
    sim.ai[sim.aiSide()].targetBuildingId = 6;
    sim.waveActivated = true;
    sim.waveActivationOffset = 32;
    sim.timedAssault = true;
    sim.bossPatched = true;
    sim.caveHeroSeen = true;
    sim.aiDifficult = 1;
    sim.ai[sim.aiSide()].upgradeCounter = 41;
    sim.ai[sim.aiSide()].harvestPercent = 150;
    sim.ai[sim.aiSide()].aggressionPercent = 75;
    sim.ai[sim.aiSide()].starvedTicks = 12;
    sim.ai[sim.aiSide()].lastPurchaseTick = 34;
    sim.ai[sim.aiSide()].lastPurchaseType = 13;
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
        SpellField f;
        f.spell = 14;
        f.x = 20;
        f.y = 21;
        f.px = 20 * kCellUnits + kCellUnits / 2;
        f.py = 21 * kCellUnits + kCellUnits / 2;
        f.pvx = 2 * kSubPixel;
        f.pvy = -kSubPixel;
        f.phase = 2;
        f.ticks = 100;
        f.period = 3;
        f.radius = 4;
        f.damage = 15;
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
    (void)initFog(fog, int(content.map.width), int(content.map.height));
    updateFog(fog, sim, content, sim.playerSide);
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
    TempPathGuard pathGuard(path);
    // Лимиты миссии пишутся в сейв целиком: ставим заведомо нестандартные,
    // чтобы проверить именно восстановление из файла, а не совпадение
    // с тем, что уже лежало в Content.
    content.limits.valid = true;
    content.limits.master = 1;
    content.limits.sides[0].maxB1 = 1;
    content.limits.sides[0].maxB2 = 2;
    content.limits.sides[0].wall = 1;
    content.limits.sides[1].maxB1 = 3;
    content.limits.sides[1].maxB2 = 4;
    content.limits.sides[1].tower = 2;
    // Задание миссии должно пережить save/load: иначе после загрузки
    // сейва другой карты F2 показывал бы старый брифинг.
    content.mission.name = "mission-save-test";
    content.mission.id = "save-test";
    content.mission.briefingLines = {"строка задания 1", "строка задания 2"};
    auto saveR = data::saveGame(sim, content, path, &fog, groups);
    std::string err = saveR ? std::string() : formatError(saveR.error());
    check("сохранение", err.empty());
    if (!err.empty()) {
        std::printf("  %s\n", err.c_str());
        return 1;
    }
    check("файл создан", !readFile(path).empty());

    // v1-совместимость: меняем только корневой format (payload и CRC не
    // трогаем), загрузчик должен применить миграционный хук.
    {
        std::string v1 = readFile(path);
        const std::size_t pos = v1.find("blackraven.save/2");
        if (pos != std::string::npos)
            v1.replace(pos, std::string("blackraven.save/2").size(),
                       "blackraven.save/1");
        const std::string v1path = "core_test_v1_save.json";
        TempPathGuard v1Guard(v1path, false);
        writeFile(v1path, v1);
        SimState v1State;
        Content v1Content = content;
        auto v1R = data::loadGame(v1State, v1Content, v1path);
        check("v1-сейв читается (миграция)", v1R.has_value());
        if (v1R) check("v1: tick совпал", v1State.tick == sim.tick);
    }

    Content copy = content;
    // Заведомо другие лимиты: если loadGame не восстановит их из сейва,
    // проверка ниже это заметит.
    copy.limits = LevelLimits{};
    copy.mission.name = "WRONG-MISSION";
    copy.mission.briefingLines.clear();
    SimState loaded;
    FogState loadedFog;
    std::vector<int> loadedGroups[10];
    auto loadR = data::loadGame(loaded, copy, path, &loadedFog, loadedGroups);
    err = loadR ? std::string() : formatError(loadR.error());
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
    check("задание миссии восстановлено",
          copy.mission.name == content.mission.name &&
              copy.mission.briefingLines == content.mission.briefingLines);
    check("tick совпал", loaded.tick == sim.tick);
    check("rng совпал", loaded.rng == sim.rng);
    check("юниты совпали", loaded.units.size() == sim.units.size());
    check("здания совпали", loaded.buildings.size() == sim.buildings.size());
    check("снапшот совпал", dumpSim(loaded) == dumpSim(sim));
    // Ресурсы: все виды и обе стороны. Лес в resources.json имеет start != 0,
    // поэтому проверка только по деньгам не заметила бы повторную прибавку
    // стартовых значений при загрузке.
    bool poolsMatch = true;
    for (int side = 0; side < 2; ++side)
        for (int k = 0; k < int(content.resources.kinds.size()); ++k)
            if (loaded.pools[std::size_t(side)].amount(side, k) !=
                sim.pools[std::size_t(side)].amount(side, k))
                poolsMatch = false;
    check("ресурсы совпали", poolsMatch);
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
        check("признак группового движения сохранён",
              loaded.units.front().groupMove &&
                  loaded.units.front().squadId == 5 &&
                  loaded.units.front().groupOrderWait == 42 &&
                  loaded.units.front().groupOrderWaitX == 13 &&
                  loaded.units.front().groupOrderWaitY == 14 &&
                  loaded.units.front().groupOrderWaiting);
        check("отложенный приказ движения сохранён",
              loaded.units.front().queuedMove);
        check("отложенный ручной каст сохранён",
              loaded.units.front().pendingSpellId == 14 &&
                  loaded.units.front().pendingSpellTargetId == 42 &&
                  loaded.units.front().pendingSpellX == 17 &&
                  loaded.units.front().pendingSpellY == 18);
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
    check("лимиты миссии восстановлены",
          copy.limits.valid && copy.limits.master == 1 &&
              copy.limits.sides[0].maxB1 == 1 &&
              copy.limits.sides[0].maxB2 == 2 &&
              copy.limits.sides[0].wall == 1 &&
              copy.limits.sides[1].maxB1 == 3 &&
              copy.limits.sides[1].maxB2 == 4 &&
              copy.limits.sides[1].tower == 2 &&
              copy.limits.lev1st == content.limits.lev1st &&
              copy.limits.pntX == content.limits.pntX &&
              copy.limits.peonWood == content.limits.peonWood &&
              copy.limits.peonGold == content.limits.peonGold);
    check("планировщик ИИ сохранён",
          loaded.ai[loaded.aiSide()].rallyX == 12 &&
              loaded.ai[loaded.aiSide()].rallyY == 13 &&
              loaded.ai[loaded.aiSide()].waveRemaining == 2 &&
              loaded.ai[loaded.aiSide()].waveUnitType == 13 &&
              loaded.ai[loaded.aiSide()].waveAwaitingPromotion &&
              loaded.ai[loaded.aiSide()].targetUnitId == 5 &&
              loaded.ai[loaded.aiSide()].targetBuildingId == 6);
    check("флаги миссий сохранены",
          loaded.waveActivated && loaded.waveActivationOffset == 32 &&
              loaded.timedAssault && loaded.bossPatched &&
              loaded.caveHeroSeen);
    check("сложность и счётчик апгрейдов ИИ сохранены",
          loaded.aiDifficult == 1 &&
              loaded.ai[loaded.aiSide()].upgradeCounter == 41);
    check("баланс ИИ сохранён",
          loaded.ai[loaded.aiSide()].harvestPercent == 150 &&
              loaded.ai[loaded.aiSide()].aggressionPercent == 75 &&
              loaded.ai[loaded.aiSide()].starvedTicks == 12 &&
              loaded.ai[loaded.aiSide()].lastPurchaseTick == 34 &&
              loaded.ai[loaded.aiSide()].lastPurchaseType == 13);
    check("смерч сохранён",
          loaded.spellFields.size() == 2 &&
              loaded.spellFields[0].drops == 6 &&
              loaded.spellFields[0].vx == -1 &&
              loaded.spellFields[0].vy == 1 &&
              loaded.spellFields[0].px ==
                  10 * kCellUnits + kCellUnits / 2 &&
              loaded.spellFields[0].py ==
                  11 * kCellUnits + kCellUnits / 2 &&
              loaded.spellFields[0].pvx == 0 &&
              loaded.spellFields[0].pvy == 0 &&
              loaded.spellFields[1].px ==
                  20 * kCellUnits + kCellUnits / 2 &&
              loaded.spellFields[1].py ==
                  21 * kCellUnits + kCellUnits / 2 &&
              loaded.spellFields[1].pvx == 2 * kSubPixel &&
              loaded.spellFields[1].pvy == -kSubPixel &&
              loaded.spellFields[1].phase == 2);
    // Зоны и триггеры должны восстанавливаться из сейва вместе с
    // определениями: иначе fired-флаги применялись бы позиционно к
    // триггерам другой карты (см. saveGame/loadGame).
    check("зоны сохранены с определениями",
          !loaded.zones.empty() && loaded.zones.back().id == 99 &&
              loaded.zones.back().name == "тест-зона" &&
              loaded.zones.back().x == 2 && loaded.zones.back().y == 3 &&
              loaded.zones.back().w == 4 && loaded.zones.back().h == 5 &&
              loaded.zones.back().side == 1);
    check("триггеры сохранены с определениями",
          !loaded.triggers.empty() && loaded.triggers.back().id == 77 &&
              loaded.triggers.back().name == "тест-триггер" &&
              loaded.triggers.back().when == TriggerWhen::Time &&
              loaded.triggers.back().zone == 99 &&
              loaded.triggers.back().count == 2 &&
              loaded.triggers.back().ticks == 1234 &&
              loaded.triggers.back().then == TriggerThen::Message &&
              loaded.triggers.back().text == "привет" &&
              loaded.triggers.back().fired);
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
        broken.tick = 123;
        Content brokenContent = content;
        const std::string mapPathBefore = brokenContent.mapPath;
        const std::size_t tilesBefore = brokenContent.map.tiles.size();
        FogState sentinelFog;
        (void)initFog(sentinelFog, int(content.map.width),
                      int(content.map.height));
        sentinelFog.seen[0] = 1;
        std::vector<int> sentinelGroups[10];
        sentinelGroups[0].push_back(777);
        auto crcR =
            data::loadGame(broken, brokenContent, path, &sentinelFog,
                           sentinelGroups);
        check("повреждённый файл отвергнут", !crcR.has_value());
        check("при ошибке состояние не изменилось", broken.tick == 123);
        check("при ошибке контент не изменился",
              brokenContent.mapPath == mapPathBefore &&
                  brokenContent.map.tiles.size() == tilesBefore);
        check("при ошибке туман не изменился", sentinelFog.seen[0] == 1);
        check("при ошибке группы не изменились",
              sentinelGroups[0].size() == 1 && sentinelGroups[0][0] == 777);
    }

    // Коды ошибок savegame.
    {
        const std::string p = "core_test_bad_format.json";
        TempPathGuard guard(p, false);
        writeFile(p, "{\"format\":\"blackraven.save/99\",\"crc\":0,"
                     "\"payload\":{}}");
        SimState s;
        Content c = content;
        auto r = data::loadGame(s, c, p);
        check("чужой формат → Unsupported",
              !r && r.error().code == br::LoadError::Code::Unsupported);
    }
    {
        SimState s;
        Content c = content;
        auto r = data::loadGame(s, c, "core_test_missing_save.json");
        check("нет файла сейва → NotFound",
              !r && r.error().code == br::LoadError::Code::NotFound);
    }
    {
        SimState s = initSim(content, simSeed);
        auto r = data::saveGame(s, content, ".");
        check("запись в каталог → IoError",
              !r && r.error().code == br::LoadError::Code::IoError);
    }

    // Реестр слотов: валидный не помечен, битый — помечен и диагностирован.
    {
        const std::string qpath = "saves/quicksave_1.json";
        TempPathGuard guard(qpath);
        SimState s = initSim(content, simSeed);
        auto sr = data::saveGame(s, content, qpath);
        check("слот для проверки записан", sr.has_value());
        bool validOk = false;
        for (const auto& x : data::listSaveSlots()) {
            if (x.path == qpath) validOk = x.exists && !x.broken;
        }
        check("валидный слот не помечен битым", validOk);

        writeFile(qpath, "{\"format\":\"blackraven.save/99\",\"crc\":0,"
                         "\"payload\":{}}");
        bool brokenOk = false;
        bool titleOk = false;
        for (const auto& x : data::listSaveSlots()) {
            if (x.path != qpath) continue;
            brokenOk = x.broken && !x.error.empty();
            titleOk = x.title.find("повреждён") != std::string::npos;
        }
        check("битый слот помечен broken+error", brokenOk);
        check("битый слот: подпись «повреждён»", titleOk);
    }

    // Ротация двух быстрых слотов и реестр 8 основных слотов.
    {
        TempPathGuard quick1("saves/quicksave_1.json");
        TempPathGuard quick2("saves/quicksave_2.json");
        TempPathGuard quickMeta("saves/quicksave_meta.json");

        SimState qSim = initSim(content, simSeed);
        qSim.tick = 100;
        auto q1 = data::quickSaveRotate(qSim, content, nullptr, nullptr);
        check("быстрый сейв 1 -> saves/quicksave_1.json",
              q1 && *q1 == "saves/quicksave_1.json");

        qSim.tick = 250;
        auto q2 = data::quickSaveRotate(qSim, content, nullptr, nullptr);
        check("быстрый сейв 2 -> saves/quicksave_2.json",
              q2 && *q2 == "saves/quicksave_2.json");

        SimState qLoaded;
        Content qCopy = content;
        auto ql = data::quickLoadLatest(qLoaded, qCopy, nullptr, nullptr);
        check("быстрая загрузка выбирает последний слот",
              ql && *ql == "saves/quicksave_2.json" &&
                  qLoaded.tick == 250);

        qSim.tick = 400;
        auto q3 = data::quickSaveRotate(qSim, content, nullptr, nullptr);
        check("быстрый сейв 3 по кругу -> saves/quicksave_1.json",
              q3 && *q3 == "saves/quicksave_1.json");

        const std::vector<data::SaveSlotInfo> slots = data::listSaveSlots();
        check("реестр содержит 2 быстрых + 8 основных слотов",
              slots.size() == 10 &&
                  data::mainSavePath(0) == "saves/save_slot1.json" &&
                  data::mainSavePath(7) == "saves/save_slot8.json");
    }

    // Контрольные группы до 48: размер сохраняется, лишние при загрузке
    // отбрасываются (инвариант тот же, что у выделения).
    {
        SimState gs = initSim(content, simSeed);
        gs.units.clear();
        std::vector<int> ids;
        for (int i = 0; i < br::kMaxSquadSize + 1; ++i) {
            UnitState u;
            u.id = i;
            u.type = 0;
            u.owner = 0;
            u.x = (2 + i % 10) * kCellUnits + kCellUnits / 2;
            u.y = (2 + i / 10) * kCellUnits + kCellUnits / 2;
            u.hp = 50;
            u.alive = true;
            gs.units.push_back(u);
            ids.push_back(i);
        }
        gs.nextUnitId = int(ids.size());
        std::vector<int> g48(ids.begin(),
                             ids.begin() + br::kMaxSquadSize);
        std::vector<int> groups[10];
        groups[0] = g48;
        groups[1] = ids;
        const std::string gpath = "core_test_groups_48.json";
        TempPathGuard gGuard(gpath);
        auto gsR = data::saveGame(gs, content, gpath, nullptr, groups);
        check("сохранение группы 48/49", gsR.has_value());
        if (gsR) {
            SimState gl;
            Content gc = content;
            std::vector<int> loadedG[10];
            auto glR = data::loadGame(gl, gc, gpath, nullptr, loadedG);
            check("загрузка группы 48/49", glR.has_value());
            if (glR) {
                check("группа из 48 сохранена",
                      loadedG[0].size() ==
                          std::size_t(br::kMaxSquadSize));
                check("лишние члены группы отброшены при загрузке",
                      loadedG[1].size() ==
                          std::size_t(br::kMaxSquadSize));
            }
        }
    }

    // Пустые массивы триггеров/зон в сейве — тоже определение состояния:
    // они не должны унаследовать триггеры ранее загруженной карты.
    {
        TempPathGuard guard("core_test_empty_triggers.json");
        SimState emptySim = initSim(content, simSeed);
        emptySim.zones.clear();
        emptySim.triggers.clear();
        auto wrote = data::saveGame(emptySim, content, guard.path);
        Content staleContent = content;
        Zone staleZone;
        staleZone.id = 501;
        staleZone.name = "stale";
        staleZone.x = 1;
        staleZone.y = 1;
        staleZone.w = 2;
        staleZone.h = 2;
        staleContent.map.zones = {staleZone};
        Trigger staleTrigger;
        staleTrigger.id = 502;
        staleTrigger.when = TriggerWhen::Time;
        staleTrigger.ticks = 1;
        staleTrigger.then = TriggerThen::Message;
        staleTrigger.text = "stale";
        staleContent.map.triggers = {staleTrigger};
        SimState loadedEmpty;
        auto read = data::loadGame(loadedEmpty, staleContent, guard.path);
        check("сейв с пустыми зонами/триггерами записан", wrote.has_value());
        check("пустые зоны/триггеры сейва очищают прежние",
              read.has_value() && loadedEmpty.zones.empty() &&
                  loadedEmpty.triggers.empty());
    }

    // Скриншот слота — путь из файла сейва; «..» не должен удалять файлы
    // за пределами разрешённого каталога. Легальный путь остаётся рабочим.
    {
        std::error_code ec;
        std::filesystem::create_directories("saves", ec);
        TempPathGuard victim("core_test_delete_victim.txt");
        TempPathGuard slot("saves/save_slot8.json");
        TempPathGuard shot("saves/test_shot.bmp");
        writeFile(victim.path, "keep");
        writeFile(slot.path, "{}");
        writeFile(shot.path, "shot");
        const bool removed = data::deleteSaveSlot(
            slot.path, "saves/../core_test_delete_victim.txt");
        check("удаление слота: screenshot с .. не удаляет чужой файл",
              removed && !fileExistsUtf8(slot.path) &&
                  fileExistsUtf8(victim.path));
        writeFile(slot.path, "{}");
        const bool safeRemoved = data::deleteSaveSlot(slot.path, shot.path);
        check("удаление слота: скриншот в saves/ удаляется",
              safeRemoved && !fileExistsUtf8(shot.path));
    }

    // Загрузка не должна доверять координатам и id из JSON.
    {
        TempPathGuard guard("core_test_oob_unit_save.json");
        SimState bad = initSim(content, simSeed);
        bad.units.clear();
        UnitState u;
        u.id = 0;
        u.type = 0;
        u.owner = 0;
        u.x = int(content.map.width) * kCellUnits + kCellUnits / 2;
        u.y = kCellUnits + kCellUnits / 2;
        u.hp = 50;
        u.alive = true;
        bad.units.push_back(u);
        bad.nextUnitId = 1;
        auto wrote = data::saveGame(bad, content, guard.path);
        SimState loaded;
        Content copy = content;
        auto read = data::loadGame(loaded, copy, guard.path);
        check("сейв: юнит вне карты отвергается",
              wrote.has_value() && !read.has_value());
    }
    {
        TempPathGuard guard("core_test_huge_unit_id.json");
        SimState huge = initSim(content, simSeed);
        huge.units.clear();
        UnitState u;
        u.id = 2147483646;
        u.type = 0;
        u.owner = 0;
        u.x = 2 * kCellUnits + kCellUnits / 2;
        u.y = 2 * kCellUnits + kCellUnits / 2;
        u.hp = 50;
        u.alive = true;
        huge.units.push_back(u);
        huge.nextUnitId = 2147483647;
        auto wrote = data::saveGame(huge, content, guard.path);
        SimState loaded;
        Content copy = content;
        std::vector<int> groups[10];
        groups[0].push_back(2147483646);
        auto read =
            data::loadGame(loaded, copy, guard.path, nullptr, groups);
        check("сейв: nextUnit/unit.id у границы int отвергается",
              wrote.has_value() && !read.has_value());
    }

    // Атомарная запись: успешная замена и отсутствие временного файла.
    {
        TempPathGuard guard("core_test_atomic.txt");
        check("атомарная запись: первая запись",
              writeFileAtomicallyUtf8(guard.path, "first") &&
                  readFile(guard.path) == "first");
        check("атомарная запись: замена существующего файла",
              writeFileAtomicallyUtf8(guard.path, "second") &&
                  readFile(guard.path) == "second");
        check("атомарная запись: временный файл удалён",
              !fileExistsUtf8(guard.path + ".tmp"));
        std::string err;
        check("атомарная запись: ошибка замены каталога",
              !writeFileAtomicallyUtf8(".", "x", &err) && !err.empty());
    }

    // Старый сейв без meta.mapPath: для JSON-уровня путь восстанавливается
    // по campaign/number, иначе «Начать с начала» откроет прежнюю карту.
    {
        TempPathGuard guard("core_test_legacy_map_path.json");
        Content sourceContent = content;
        sourceContent.levelFile.fromJson = true;
        sourceContent.levelFile.number = 2;
        sourceContent.levelFile.campaign = "human";
        sourceContent.mapPath = "legacy_marker_path.json";
        sourceContent.levelFile.path = sourceContent.mapPath;
        SimState legacy = initSim(content, simSeed);
        auto wrote = data::saveGame(legacy, sourceContent, guard.path);

        json::Value root;
        std::string perr;
        bool edited = wrote.has_value() &&
                      json::parseFile(guard.path, root, perr);
        if (edited) {
            json::Value* payload =
                const_cast<json::Value*>(root.find("payload"));
            json::Value* meta =
                payload ? const_cast<json::Value*>(payload->find("meta"))
                        : nullptr;
            if (meta && meta->isObject()) {
                auto& fields = meta->obj;
                fields.erase(
                    std::remove_if(
                        fields.begin(), fields.end(),
                        [](const auto& kv) { return kv.first == "mapPath"; }),
                    fields.end());
            }
            json::Value* crc =
                const_cast<json::Value*>(root.find("crc"));
            if (crc && payload) {
                crc->num = double(data::crc32(json::dump(*payload)));
                writeFile(guard.path, json::dump(root));
            } else {
                edited = false;
            }
        }

        SimState loadedLegacy;
        Content target = content;
        target.mapPath = "different_current.map";
        target.levelFile.path = target.mapPath;
        const std::string expected =
            data::levelPath(content.manifest, "human", 2);
        bool readOk = false;
        if (edited) {
            auto read = data::loadGame(loadedLegacy, target, guard.path);
            readOk = read.has_value();
        }
        check("старый сейв без mapPath: путь восстановлен по campaign/number",
              edited && readOk && !expected.empty() &&
                  target.mapPath == expected &&
                  target.levelFile.path == expected);
    }

    // summoned — единственный источник истины: тип 19 сам по себе не делает
    // скелета временным призывом (решение 2026-12-30, старые сейвы не важны).
    {
        TempPathGuard guard("core_test_legacy_skeleton.json");
        SimState legacy = initSim(content, simSeed);
        UnitState skeleton;
        skeleton.id = legacy.nextUnitId++;
        skeleton.type = 19;
        skeleton.owner = 0;
        skeleton.x = 5 * kCellUnits + kCellUnits / 2;
        skeleton.y = 5 * kCellUnits + kCellUnits / 2;
        skeleton.hp = 38;
        skeleton.mana = 208;
        skeleton.summoned = false;
        legacy.units.clear();
        legacy.units.push_back(skeleton);
        auto wrote = data::saveGame(legacy, content, guard.path);
        SimState loaded;
        Content copy = content;
        auto read = data::loadGame(loaded, copy, guard.path);
        check("сейв: тип 19 без summoned остаётся обычным юнитом",
              wrote.has_value() && read.has_value() &&
                  loaded.units.size() == 1 && loaded.units[0].type == 19 &&
                  !loaded.units[0].summoned);
    }

    // Отложенная оплата стройки: новый сейв сохраняет признак неоплаченного
    // приказа, а старый сейв без поля считается уже оплаченным (иначе
    // стоимость списалась бы повторно при первом тике на площадке).
    {
        TempPathGuard guard("core_test_build_cost_pending.json");
        SimState pending = initSim(content, simSeed);
        UnitState* builder = nullptr;
        for (UnitState& u : pending.units)
            if (u.alive) {
                builder = &u;
                break;
            }
        const BuildingInfo* building =
            content.rules.buildingByKey("hut");
        if (!building && !content.rules.buildings.empty())
            building = &content.rules.buildings.front();
        const int pendingId = builder ? builder->id : -1;
        const int pendingType = building ? building->id : -1;
        if (builder && building) {
            builder->buildType = building->id;
            builder->buildId = -1;
            builder->buildSiteX = 12;
            builder->buildSiteY = 12;
            builder->buildTicksLeft = 40;
            builder->buildCostPending = true;
            builder->action = UnitAction::Build;
        }
        auto wrote = data::saveGame(pending, content, guard.path);
        SimState loaded;
        Content copy = content;
        auto read = data::loadGame(loaded, copy, guard.path);
        const UnitState* loadedBuilder = loaded.findUnit(pendingId);
        check("сейв: неоплаченный приказ стройки сохранён",
              wrote.has_value() && read.has_value() && pendingId >= 0 &&
                  loadedBuilder && loadedBuilder->buildType == pendingType &&
                  loadedBuilder->buildId < 0 &&
                  loadedBuilder->buildCostPending);
    }

    // Совместимость: в старом сейве поля нет. Удаляем его из сохранённого
    // JSON, пересчитываем CRC и проверяем, что приказ читается как оплаченный.
    {
        TempPathGuard guard("core_test_legacy_build_cost.json");
        SimState pending = initSim(content, simSeed);
        UnitState* builder = nullptr;
        for (UnitState& u : pending.units)
            if (u.alive) {
                builder = &u;
                break;
            }
        const BuildingInfo* building =
            content.rules.buildingByKey("hut");
        if (!building && !content.rules.buildings.empty())
            building = &content.rules.buildings.front();
        const int pendingId = builder ? builder->id : -1;
        if (builder) {
            builder->buildType = building ? building->id : -1;
            builder->buildId = -1;
            builder->buildCostPending = true;
        }
        auto wrote = data::saveGame(pending, content, guard.path);
        json::Value root;
        std::string perr;
        bool edited = wrote.has_value() &&
                      json::parseFile(guard.path, root, perr);
        if (edited) {
            json::Value* payload =
                const_cast<json::Value*>(root.find("payload"));
            json::Value* units =
                payload ? const_cast<json::Value*>(payload->find("units"))
                        : nullptr;
            if (units && units->isArray()) {
                for (json::Value& unit : units->arr) {
                    if (!unit.isObject()) continue;
                    auto& fields = unit.obj;
                    fields.erase(
                        std::remove_if(
                            fields.begin(), fields.end(),
                            [](const auto& kv) {
                                return kv.first == "buildCostPending";
                            }),
                        fields.end());
                }
            }
            json::Value* crc =
                const_cast<json::Value*>(root.find("crc"));
            if (crc && payload)
                crc->num = double(data::crc32(json::dump(*payload)));
            else
                edited = false;
            if (edited) edited = writeFile(guard.path, json::dump(root));
        }
        SimState loaded;
        Content copy = content;
        auto read = data::loadGame(loaded, copy, guard.path);
        const UnitState* loadedBuilder = loaded.findUnit(pendingId);
        check("сейв: старый приказ без поля считается уже оплаченным",
              edited && read.has_value() && pendingId >= 0 &&
                  loadedBuilder && !loadedBuilder->buildCostPending);
    }

    std::printf("итог: %s\n", fails == 0 ? "сейвы работают" : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
