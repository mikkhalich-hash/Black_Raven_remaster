// game/headless_runner — режимы без главного цикла: реализация.
//
// Подробное описание — в game/headless_runner.h.
//
// Зависимости: SDL3, core (sim, content, rules, json), game/cli_options.
#include "game/headless_runner.h"

#include "game/ai_tests.h"
#include "game/campaign_smoke.h"
#include "game/core_tests.h"
#include "game/input_tests.h"
#include "game/level_tests.h"
#include "game/queue_tests.h"
#include "game/mission2_regression_tests.h"
#include "game/restart_tests.h"
#include "game/render_tests.h"
#include "game/save_tests.h"
#include "game/all_tests.h"

#include "data/savegame.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/json.h"
#include "core/file_io.h"
#include "core/fog.h"
#include "core/sim.h"
#include "core/sim_world.h"
#include "game/keys.h"
#include "ui/ui_config.h"

namespace {

// Проверка данных: ссылки между файлами и загрузка ui.json/keys.json.
//
// Вход: content — уже загруженное содержание.
// Выход: 0, если ошибок нет; иначе 1 (ошибки напечатаны).
int validateData(br::Content& content) {
    int errors = 0;
    auto bad = [&](const std::string& msg) {
        std::printf("  ошибка: %s\n", msg.c_str());
        ++errors;
    };

    // buildings.produces → существующий юнит.
    for (const br::BuildingInfo& b : content.rules.buildings)
        for (int t : b.produces)
            if (!content.rules.unit(t))
                bad("buildings: " + b.key + " produces " + std::to_string(t) +
                    " — нет такого юнита");

    // buildings.menu.branches → существующая ветка tech.json.
    for (const br::BuildingInfo& b : content.rules.buildings)
        for (const std::string& branch : b.researchBranches)
            if (!br::findResearch(content.tech, branch))
                bad("buildings: " + b.key + " branch " + branch +
                    " — нет такой ветки");

    // tech.building_type → существующее здание.
    for (const br::Research& r : content.tech.research)
        if (r.buildingType >= 0 && !content.rules.building(r.buildingType))
            bad("tech: " + r.id + " building_type " +
                std::to_string(r.buildingType) + " — нет такого здания");

    // Звуки: каждый wav из sounds.json должен существовать.
    // Проверяем через SDL: в путях есть кириллица, а std::fopen на Windows
    // её не понимает (SDL читает UTF-8).
    for (const br::SoundEffect& e : content.sounds.effects) {
        SDL_IOStream* io = SDL_IOFromFile(e.wav.c_str(), "rb");
        if (!io) {
            bad("sounds: " + e.wav + " — нет файла");
        } else {
            SDL_CloseIO(io);
        }
    }

    // ui.json.
    UiConfig ui;
    const std::string uiErr = loadUi("assets/data/ui.json", ui);
    if (!uiErr.empty()) bad("ui.json: " + uiErr);

    // Заставки и экраны кампании: все файлы должны существовать.
    auto checkScreen = [&](const std::string& label,
                           const std::string& file) {
        if (file.empty()) return;
        const std::string full = ui.screens.resolve(file);
        SDL_IOStream* io = SDL_IOFromFile(full.c_str(), "rb");
        if (!io) bad("screens (" + label + "): " + full + " — нет файла");
        else SDL_CloseIO(io);
    };
    for (const UiSplashItem& sp : ui.screens.startup)
        checkScreen("startup", sp.image);
    checkScreen("defeat", ui.screens.defeat);
    checkScreen("victory_human", ui.screens.victoryHuman);
    checkScreen("victory_kung", ui.screens.victoryKung);
    for (const std::string& img : ui.screens.briefingHuman)
        checkScreen("briefing_human", img);
    for (const std::string& img : ui.screens.briefingKung)
        checkScreen("briefing_kung", img);

    // keys.json (предупреждения — замечания, не ошибки).
    br::KeyConfig keys = br::defaultKeys();
    std::vector<std::string> warns;
    const std::string kErr = br::loadKeys("assets/data/keys.json", keys, &warns);
    if (!kErr.empty()) bad("keys.json: " + kErr);
    for (const std::string& w : warns) std::printf("  замечание: %s\n", w.c_str());

    if (br::validateAtlases(content) != 0) {
        std::printf("атласы: обнаружены ошибки PNG\n");
        ++errors;
    }

    std::printf("проверка данных: ошибок %d\n", errors);
    return errors == 0 ? 0 : 1;
}

}  // namespace

int runHeadlessMode(const LaunchOptions& opts, br::Content& content,
                    const std::string& manifestPath) {
    if (opts.validateData) return validateData(content);
    if (opts.cliTest == "png-assets") {
        UiConfig ui;
        const std::string uiErr = loadUi("assets/data/ui.json", ui);
        if (!uiErr.empty()) {
            std::printf("ui.json: %s\n", uiErr.c_str());
            return 1;
        }
        return br::runPngAssetsTests(content, ui.fontPath);
    }
    // Кампания целиком: грузит уровни сама, поэтому идёт до остальных
    // режимов, которым нужно уже загруженное содержание.
    if (opts.cliTest == "campaign-smoke")
        return br::runCampaignSmoke(manifestPath, opts.modsList,
                                    /*ticks=*/0, opts.simSeed);
    if (opts.cliTest == "levels") return br::runLevelTests();
    if (opts.cliTest == "queue")
        return br::runQueueTests(content, opts.simSeed);
    if (opts.cliTest == "ai") return br::runAITests(content, opts.simSeed);
    if (opts.cliTest == "ai-hold")
        return br::runAIHoldTests(content, opts.simSeed);
    if (opts.cliTest == "ai-building")
        return br::runAIBuildingTests(content, opts.simSeed);
    if (opts.cliTest == "ai-target")
        return br::runAITargetTests(content, opts.simSeed);
    if (opts.cliTest == "ai-limits")
        return br::runAILimitProfileTests(content, opts.simSeed);
    if (opts.cliTest == "ai-mage-retreat")
        return br::runAIMageRetreatTests(content, opts.simSeed);
    if (opts.cliTest == "ai-start-workers")
        return br::runAIStartWorkerTests(content, opts.simSeed);
    if (opts.cliTest == "ai-mage-spell")
        return br::runAIMageSpellTests(content, opts.simSeed);
    if (opts.cliTest == "ai-target-retry")
        return br::runAITargetRetryTests(content, opts.simSeed);
    if (opts.cliTest == "ai-small-fixes")
        return br::runAISmallFixesTests(content, opts.simSeed);
    if (opts.cliTest == "ai-aggression")
        return br::runAIAggressionTests(content, opts.simSeed);
    if (opts.cliTest == "ai-waves-require-producer")
        return br::runAIWavesRequireProducerTests(content, opts.simSeed);
    if (opts.cliTest == "restart-map-reset")
        return br::runRestartMapResetTests(content, opts.simSeed);
    if (opts.cliTest == "drop-blocked-loop")
        return br::runDropBlockedLoopTest(content, opts.simSeed);
    if (opts.cliTest == "building-overlap-tiles")
        return br::runBuildingOverlapTilesTest(content, opts.simSeed);
    if (opts.cliTest == "ai-guard-mine-watch")
        return br::runAiGuardMineWatchTest(content, opts.simSeed);
    if (opts.cliTest == "combat-chokepoint-queue")
        return br::runCombatChokepointQueueTest(content, opts.simSeed);
    if (opts.cliTest == "attack-building-align")
        return br::runAttackBuildingAlignTests(content, opts.simSeed);
    if (opts.cliTest == "melee-adjacent-edge")
        return br::runMeleeAdjacentEdgeTest(content, opts.simSeed);
    if (opts.cliTest == "drop-unreachable-fallback")
        return br::runDropUnreachableFallbackTest(content, opts.simSeed);
    if (opts.cliTest == "forest-origin-stable")
        return br::runForestOriginStableTest(content, opts.simSeed);
    if (opts.cliTest == "ui-building-repair-fixes")
        return br::runUiBuildingRepairFixesTests(content,
                                                 "assets/manifest.json");
    if (opts.cliTest == "mine-click-jitter")
        return br::runMineClickJitterTests(content, opts.simSeed);
    if (opts.cliTest == "guard-reaction")
        return br::runGuardReactionTests(content, opts.simSeed);
    if (opts.cliTest == "mage-behavior")
        return br::runMageBehaviorTests(content, opts.simSeed);
    if (opts.cliTest == "squad-corridor-attack")
        return br::runSquadCorridorAttackTests(content, opts.simSeed);
    if (opts.cliTest == "spells")
        return br::runAllTests(content, opts.simSeed) == 0 ? 0 : 1;
    if (opts.cliTest == "save")
        return br::runSaveTests(content, opts.simSeed);
    if (opts.cliTest == "water") return br::runWaterTests();
    if (opts.cliTest == "input")
        return br::runInputTests(content, opts.simSeed);
    if (opts.cliTest == "core")
        return br::runCoreTests(content, opts.simSeed, opts.coreTestShard);
    if (opts.cliTest == "manifest-parity") return br::runManifestParity();
    if (opts.cliTest == "building-menu-parity")
        return br::runBuildingMenuParity();
    if (opts.cliTest == "unit-menu-parity") return br::runUnitMenuParity();
    if (opts.cliTest == "effects-parity") return br::runEffectsParity();
    if (opts.cliTest == "corpses-parity") return br::runCorpsesParity();
    if (opts.cliTest == "sounds-parity") return br::runSoundsParity();
    if (opts.cliTest == "content-parity") return br::runContentParity();
    if (opts.cliTest == "tasks-parity") return br::runTasksParity();
    if (opts.cliTest == "terrain-parity") return br::runTerrainParity();
    if (opts.cliTest == "primitives-parity") return br::runPrimitivesParity();
    if (opts.cliTest == "golden-loaders") return br::runGoldenLoaders();

    if (opts.simTest || opts.headlessTicks >= 0) {
        // Симуляция без окна: тот же путь, что в игре, но без SDL.
        br::SimState sim = br::initSim(content, opts.simSeed);
        std::printf("симуляция: юнитов %zu, зданий %zu, зерно %u\n",
                    sim.units.size(), sim.buildings.size(), sim.rng);

        if (opts.simTest) {
            // Два прогона с одним зерном должны дать одинаковый снапшот.
            br::SimState a = br::initSim(content, opts.simSeed);
            br::SimState b = br::initSim(content, opts.simSeed);
            for (int t = 0; t < 200; ++t) {
                br::stepSim(a, content);
                br::stepSim(b, content);
            }
            const std::string sa = br::dumpSim(a);
            const std::string sb = br::dumpSim(b);
            const bool same = (sa == sb);
            std::printf("  прогон A: тик %d, rng %u\n", a.tick, a.rng);
            std::printf("  прогон B: тик %d, rng %u\n", b.tick, b.rng);
            std::printf("  снапшоты %s\n", same ? "совпадают" : "РАЗЛИЧАЮТСЯ");

            // Разные зёрна должны давать разные состояния ГПСЧ.
            br::SimState c = br::initSim(content, opts.simSeed ^ 0x9E3779B9u);
            for (int t = 0; t < 200; ++t) br::stepSim(c, content);
            const bool differ = (br::dumpSim(c) != sa);
            std::printf("  другое зерно даёт другое состояние: %s\n",
                        differ ? "да" : "НЕТ");

            return (same && differ) ? 0 : 1;
        }

        // Тот же порядок, что в интерактивной сессии: шаг с туманом, затем
        // применение изменений мира (рубка/стройка/руины), иначе карта в
        // сейве разойдётся с состоянием.
        br::FogState fog;
        const bool haveFog = br::initFog(
            fog, int(content.map.width), int(content.map.height));
        if (haveFog)
            br::updateFog(fog, sim, content.rules, sim.playerSide);
        for (int t = 0; t < opts.headlessTicks; ++t) {
            br::stepSim(sim, content, haveFog ? &fog : nullptr);
            br::applyNewBuildings(sim, content);
            br::applyDestroyedBuildings(sim, content);
            br::applyFelledTrees(sim, content);
            br::applyBuiltTiles(sim, content);
            br::applyRazedWalls(sim, content);
            if (haveFog)
                br::updateFog(fog, sim, content.rules, sim.playerSide);
        }
        std::printf("  после %d тиков: тик %d, rng %u\n", opts.headlessTicks,
                    sim.tick, sim.rng);
        if (!opts.savePath.empty()) {
            std::vector<int> groups[10];
            auto saveR = br::data::saveGame(
                sim, content, opts.savePath, haveFog ? &fog : nullptr,
                groups);
            if (!saveR) {
                std::printf("  сохранение: %s\n",
                            br::formatError(saveR.error()).c_str());
                return 1;
            }
            std::printf("  сохранено: %s\n", opts.savePath.c_str());
        }

        if (!opts.dumpPath.empty()) {
            const std::string text = br::dumpSim(sim);
            std::FILE* f = br::openFileUtf8(opts.dumpPath, "wb");
            if (!f) {
                std::printf("не записать %s\n", opts.dumpPath.c_str());
                return 1;
            }
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
            std::printf("  снапшот: %s (%zu байт)\n", opts.dumpPath.c_str(),
                        text.size());
        }
        return 0;
    }

    if (opts.moveTest) {
        // Проверка движения: отдаём приказ и смотрим, дойдёт ли юнит.
        br::SimState sim = br::initSim(content, opts.simSeed);

        // Берём первого живого юнита игрока и цель через всю карту.
        const br::UnitState* startUnit = nullptr;
        for (const br::UnitState& u : sim.units)
            if (u.alive) { startUnit = &u; break; }

        if (!startUnit) {
            std::printf("движение: на карте нет живых юнитов\n");
            return 1;
        }

        const int unitId = startUnit->id;
        const int startX = int(startUnit->x) / br::kCellUnits;
        const int startY = int(startUnit->y) / br::kCellUnits;
        const int goalX = int(content.map.width) - 3;
        const int goalY = int(content.map.height) / 2;

        std::printf("движение: юнит %d из (%d,%d) в (%d,%d)\n",
                    unitId, startX, startY, goalX, goalY);
        if (!br::orderMove(sim, unitId, goalX, goalY)) {
            std::printf("  приказ не принят\n");
            return 1;
        }

        const int kMaxTicks = 4000;
        int ticks = 0;
        for (; ticks < kMaxTicks; ++ticks) {
            br::stepSim(sim, content);
            const br::UnitState* u = sim.findUnit(unitId);
            if (!u || !u->alive || u->action != br::UnitAction::Move) break;
        }

        const br::UnitState* u = sim.findUnit(unitId);
        if (!u || !u->alive) {
            std::printf("  через %d тиков: юнит пропал или погиб\n",
                        ticks + 1);
            return 1;
        }
        const int endX = u->x / br::kCellUnits;
        const int endY = u->y / br::kCellUnits;
        const bool arrived = (endX == goalX && endY == goalY);
        std::printf("  через %d тиков: клетка (%d,%d), действие %d\n",
                    ticks + 1, endX, endY, int(u->action));
        std::printf("  %s\n", arrived ? "дошёл" : "НЕ дошёл");
        return arrived ? 0 : 1;
    }

    return -1;
}

int runAudioTestMode(const LaunchOptions& opts, br::MusicPlayer& music,
                     const br::Rules& rules,
                     const std::vector<std::string>& trackFiles) {
    if (opts.fxUnit >= 0) {
        // Звук берётся из описания юнита: выстрел, иначе удар, иначе попадание.
        const br::UnitStats* st = nullptr;
        for (const br::UnitStats& u : rules.units)
            if (u.id == opts.fxUnit) st = &u;
        int fx = -1;
        const char* kind = "";
        if (st) {
            if (st->soundShot >= 0) { fx = st->soundShot; kind = "выстрел"; }
            else if (st->soundAttack >= 0) { fx = st->soundAttack; kind = "удар"; }
            else if (!st->soundImpact.empty()) { fx = st->soundImpact.front(); kind = "попадание"; }
        }
        if (fx < 0) {
            std::printf("у юнита %d нет звука\n", opts.fxUnit);
        } else {
            br::json::Value snd;
            std::string serr, wav;
            int ms = 200;
            if (br::json::parseFile("assets/data/sounds.json", snd, serr)) {
                if (const br::json::Value* list = snd.find("effects"))
                    for (const br::json::Value& e : list->items()) {
                        const br::json::Value* id = e.find("id");
                        if (!id || id->asInt(-1) != fx) continue;
                        if (const br::json::Value* w = e.find("wav")) wav = w->asString();
                        if (const br::json::Value* m = e.find("duration_ms")) ms = m->asInt(200);
                    }
            }
            if (wav.empty() || !music.init() || !music.playWav(wav))
                std::printf("не удалось проиграть звук %d\n", fx);
            else {
                std::printf("юнит %d: %s, эффект %d (%s), %d мс\n",
                            opts.fxUnit, kind, fx, wav.c_str(), ms);
                SDL_Delay(Uint32(ms + 60));
            }
        }
        return 0;
    }

    if (opts.fxTest >= 0) {
        // Проверка эффекта боя: играем WAV из каталога и выходим.
        br::json::Value snd;
        std::string serr;
        std::string fxPath;
        int fxMs = 200;
        if (br::json::parseFile("assets/data/sounds.json", snd, serr)) {
            if (const br::json::Value* list = snd.find("effects")) {
                for (const br::json::Value& e : list->items()) {
                    const br::json::Value* id = e.find("id");
                    if (!id || id->asInt(-1) != opts.fxTest) continue;
                    if (const br::json::Value* w = e.find("wav"))
                        fxPath = w->asString();
                    if (const br::json::Value* ms = e.find("duration_ms"))
                        fxMs = ms->asInt(200);
                }
            }
        }
        if (fxPath.empty()) {
            std::printf("эффект %d не найден в sounds.json\n", opts.fxTest);
        } else if (!music.init() || !music.playWav(fxPath)) {
            std::printf("не удалось проиграть %s\n", fxPath.c_str());
        } else {
            std::printf("эффект %d: %s, %d мс\n", opts.fxTest, fxPath.c_str(), fxMs);
            SDL_Delay(Uint32(fxMs + 60));
        }
        return 0;
    }

    if (opts.musicTest) {
        // Проверка звука без окна: запускаем трек, ждём и печатаем итог.
        std::printf("треков в реестре: %zu\n", trackFiles.size());
        if (music.playing()) {
            SDL_Delay(800);
            std::printf("  отдано в звук: %llu байт\n",
                        static_cast<unsigned long long>(music.pushedBytes()));
            std::printf("играет: %s, состояние %s\n",
                        music.currentTrack().c_str(),
                        music.playing() ? "да" : "нет");
        } else {
            std::printf("музыка не запустилась\n");
        }
        return 0;
    }

    return -1;
}
