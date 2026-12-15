// game/cli_options — разбор аргументов: реализация.
//
// Подробное описание — в game/cli_options.h.
//
// Зависимости: стандартная библиотека.
#include "game/cli_options.h"

#include <cstdlib>

namespace {

// Читает пару "X,Y" из строки.
//
// Вход: val — строка вида "123,456".
// Выход: true и заполненные x/y при успехе; false, если запятой нет.
bool parsePair(const std::string& val, int& x, int& y) {
    const std::size_t comma = val.find(',');
    if (comma == std::string::npos) return false;
    x = std::atoi(val.substr(0, comma).c_str());
    y = std::atoi(val.substr(comma + 1).c_str());
    return true;
}

}  // namespace

LaunchOptions parseArgs(int argc, char** argv) {
    LaunchOptions o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--map" && i + 1 < argc) o.mapPath = argv[++i];
        else if (a == "--level" && i + 1 < argc) {
            const std::string value = argv[++i];
            const bool digits = !value.empty() &&
                value.find_first_not_of("0123456789") == std::string::npos;
            if (digits) o.levelNumber = std::atoi(value.c_str());
            else o.levelPath = value;
        }
        else if (a == "--campaign" && i + 1 < argc) o.campaign = argv[++i];
        else if (a == "--list-levels") o.listLevels = true;
        else if (a == "--help" || a == "-h") o.help = true;
        else if (a == "--mods" && i + 1 < argc) {
            const std::string list = argv[++i];
            std::size_t pos = 0;
            while (pos <= list.size()) {
                const std::size_t comma = list.find(',', pos);
                const std::string id = list.substr(pos, comma - pos);
                if (!id.empty()) o.modsList.push_back(id);
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
        }
        else if (a == "--shot" && i + 1 < argc) o.shotPath = argv[++i];
        else if (a == "--save" && i + 1 < argc) o.savePath = argv[++i];
        else if (a == "--load" && i + 1 < argc) o.loadPath = argv[++i];
        else if (a == "--flip-units") o.flipUnits = true;
        else if (a == "--debug-cells") o.debugCells = true;
        else if (a == "--no-music") o.noMusic = true;
        else if (a == "--music-test") o.musicTest = true;
        else if (a == "--fx" && i + 1 < argc) o.fxTest = std::atoi(argv[++i]);
        else if (a == "--fx-unit" && i + 1 < argc) o.fxUnit = std::atoi(argv[++i]);
        else if (a == "--resources-test") o.cliTest = "resources";
        else if (a == "--level-test") o.cliTest = "levels";
        else if (a == "--queue-test") o.cliTest = "queue";
        else if (a == "--ai-test") o.cliTest = "ai";
        else if (a == "--ai-hold-test") o.cliTest = "ai-hold";
        else if (a == "--ai-building-test") o.cliTest = "ai-building";
        else if (a == "--ai-target-test") o.cliTest = "ai-target";
        else if (a == "--ai-limits-test") o.cliTest = "ai-limits";
        else if (a == "--ai-mage-retreat-test") o.cliTest = "ai-mage-retreat";
        else if (a == "--ai-start-workers-test") o.cliTest = "ai-start-workers";
        else if (a == "--ai-mage-spell-test") o.cliTest = "ai-mage-spell";
        else if (a == "--ai-target-retry-test") o.cliTest = "ai-target-retry";
        else if (a == "--ai-small-fixes-test") o.cliTest = "ai-small-fixes";
        else if (a == "--ai-aggression-test") o.cliTest = "ai-aggression";
        else if (a == "--ai-waves-require-producer-test")
            o.cliTest = "ai-waves-require-producer";
        else if (a == "--restart-map-reset-test") o.cliTest = "restart-map-reset";
        else if (a == "--mine-depleted-radius-test") o.cliTest = "mine-radius";
        else if (a == "--drop-blocked-loop-test") o.cliTest = "drop-blocked-loop";
        else if (a == "--building-overlap-tiles-test")
            o.cliTest = "building-overlap-tiles";
        else if (a == "--ai-guard-mine-watch-test")
            o.cliTest = "ai-guard-mine-watch";
        else if (a == "--combat-chokepoint-queue-test")
            o.cliTest = "combat-chokepoint-queue";
        else if (a == "--attack-building-align-test")
            o.cliTest = "attack-building-align";
        else if (a == "--melee-adjacent-edge-test")
            o.cliTest = "melee-adjacent-edge";
        else if (a == "--drop-unreachable-fallback-test")
            o.cliTest = "drop-unreachable-fallback";
        else if (a == "--forest-origin-stable-test")
            o.cliTest = "forest-origin-stable";
        else if (a == "--ui-building-repair-fixes-test")
            o.cliTest = "ui-building-repair-fixes";
        else if (a == "--mine-click-jitter-test")
            o.cliTest = "mine-click-jitter";
        else if (a == "--guard-reaction-test")
            o.cliTest = "guard-reaction";
        else if (a == "--mage-behavior-test")
            o.cliTest = "mage-behavior";
        else if (a == "--squad-corridor-attack-test")
            o.cliTest = "squad-corridor-attack";
        else if (a == "--spell-test") o.cliTest = "spells";
        else if (a == "--save-test") o.cliTest = "save";
        else if (a == "--water-test") o.cliTest = "water";
        else if (a == "--png-assets-test") o.cliTest = "png-assets";
        else if (a == "--input-test") o.cliTest = "input";
        else if (a == "--core-test") o.cliTest = "core";
        else if (a == "--core-test-shard" && i + 1 < argc)
            o.coreTestShard = std::atoi(argv[++i]);
    else if (a == "--manifest-parity") o.cliTest = "manifest-parity";
    else if (a == "--building-menu-parity") o.cliTest = "building-menu-parity";
    else if (a == "--unit-menu-parity") o.cliTest = "unit-menu-parity";
    else if (a == "--effects-parity") o.cliTest = "effects-parity";
    else if (a == "--corpses-parity") o.cliTest = "corpses-parity";
    else if (a == "--sounds-parity") o.cliTest = "sounds-parity";
    else if (a == "--content-parity") o.cliTest = "content-parity";
    else if (a == "--tasks-parity") o.cliTest = "tasks-parity";
    else if (a == "--terrain-parity") o.cliTest = "terrain-parity";
    else if (a == "--primitives-parity") o.cliTest = "primitives-parity";
    else if (a == "--golden-loaders") o.cliTest = "golden-loaders";
        else if (a == "--headless" && i + 1 < argc) o.headlessTicks = std::atoi(argv[++i]);
        else if (a == "--dump" && i + 1 < argc) o.dumpPath = argv[++i];
        else if (a == "--export-mission" && i + 1 < argc) o.exportMission = argv[++i];
        else if (a == "--menu-shot" && i + 1 < argc) o.menuShot = argv[++i];
        else if (a == "--pause-shot" && i + 1 < argc) o.pauseShot = argv[++i];
        else if (a == "--settings-shot" && i + 1 < argc) o.settingsShot = argv[++i];
        else if (a == "--research-shot" && i + 1 < argc) o.researchShot = argv[++i];
        else if (a == "--end-shot" && i + 1 < argc) o.endShot = argv[++i];
        else if (a == "--missions-shot" && i + 1 < argc) o.missionsShot = argv[++i];
        else if (a == "--missions-test") o.cliTest = "missions";
        else if (a == "--debug-test") o.cliTest = "debug";
        else if (a == "--limits-test") o.cliTest = "limits";
        else if (a == "--stump-test") o.cliTest = "stump";
        else if (a == "--narrow-harvest-test") o.cliTest = "narrow-harvest";
        else if (a == "--campaign-smoke") o.cliTest = "campaign-smoke";
        else if (a == "--end-test") o.cliTest = "end";
        else if (a == "--settings-test") o.cliTest = "settings";
        else if (a == "--research-screen-test") o.cliTest = "research-screen";
        else if (a == "--seed" && i + 1 < argc)
            o.simSeed = std::uint32_t(std::strtoul(argv[++i], nullptr, 10));
        else if (a == "--sim-test") o.simTest = true;
        else if (a == "--move-test") o.moveTest = true;
        else if (a == "--group-test") o.cliTest = "group";
        else if (a == "--fight-test") o.cliTest = "fight";
        else if (a == "--area-test") o.cliTest = "area";
        else if (a == "--answer-test") o.cliTest = "answer";
        else if (a == "--attack" && i + 1 < argc) o.attackId = std::atoi(argv[++i]);
        else if (a == "--edge-test") o.cliTest = "edge";
        else if (a == "--raise-test") o.cliTest = "raise";
        else if (a == "--fog-test") o.cliTest = "fog";
        else if (a == "--idle-test") o.cliTest = "idle";
        else if (a == "--tech-test") o.cliTest = "tech";
        else if (a == "--dir-test" && i + 1 < argc) o.dirTest = std::atoi(argv[++i]);
        else if (a == "--approach-test") o.cliTest = "approach";
        else if (a == "--triggers-test") o.cliTest = "triggers";
        else if (a == "--groups-test") o.cliTest = "groups";
        else if (a == "--economy-test") o.cliTest = "economy";
        else if (a == "--keys-test") o.cliTest = "keys";
        else if (a == "--build-test") o.cliTest = "build";
        else if (a == "--hire-test") o.cliTest = "hire";
        else if (a == "--research-test") o.cliTest = "research";
        else if (a == "--stack-test") o.cliTest = "stack";
        else if (a == "--sound-test") o.cliTest = "sound";
        else if (a == "--menu-test") o.cliTest = "menu";
        else if (a == "--group-num" && i + 1 < argc) o.groupNum = std::atoi(argv[++i]);
        else if (a == "--place-demo" && i + 1 < argc)
            parsePair(argv[++i], o.placeX, o.placeY);
        else if (a == "--give" && i + 1 < argc)
            parsePair(argv[++i], o.giveMoney, o.giveWood);
        else if (a == "--build-demo" && i + 1 < argc)
            parsePair(argv[++i], o.buildX, o.buildY);
        else if (a == "--harvest-demo" && i + 1 < argc)
            parsePair(argv[++i], o.harvestX, o.harvestY);
        else if (a == "--order-all" && i + 1 < argc)
            parsePair(argv[++i], o.orderAllX, o.orderAllY);
        else if (a == "--box-sim" && i + 4 < argc) {
            o.boxSimX0 = std::atoi(argv[++i]);
            o.boxSimY0 = std::atoi(argv[++i]);
            o.boxSimX1 = std::atoi(argv[++i]);
            o.boxSimY1 = std::atoi(argv[++i]);
        }
        else if (a == "--raise-demo") o.raiseDemo = true;
        else if (a == "--click-test" && i + 2 < argc) {
            o.clickX = std::atoi(argv[++i]);
            o.clickY = std::atoi(argv[++i]);
        }
        else if (a == "--box-test" && i + 4 < argc) {
            o.boxX0 = std::atoi(argv[++i]);
            o.boxY0 = std::atoi(argv[++i]);
            o.boxX1 = std::atoi(argv[++i]);
            o.boxY1 = std::atoi(argv[++i]);
        }
        else if (a == "--select" && i + 1 < argc) o.selectId = std::atoi(argv[++i]);
        else if (a == "--cmd-page" && i + 1 < argc) o.cmdPage = std::atoi(argv[++i]);
        else if (a == "--select-building" && i + 1 < argc) o.buildingId = std::atoi(argv[++i]);
        else if (a == "--debug-place" && i + 1 < argc) o.debugPlace = std::atoi(argv[++i]);
        else if (a == "--order" && i + 1 < argc) {
            // Принимаем и "X,Y", и два отдельных числа.
            const std::string val = argv[++i];
            const std::size_t comma = val.find(',');
            if (comma != std::string::npos) {
                o.orderX = std::atoi(val.c_str());
                o.orderY = std::atoi(val.c_str() + comma + 1);
            } else if (i + 1 < argc) {
                o.orderX = std::atoi(val.c_str());
                o.orderY = std::atoi(argv[++i]);
            }
        }
        else if (a == "--warmup" && i + 1 < argc) o.warmupTicks = std::atoi(argv[++i]);
        else if (a == "--water-phase" && i + 1 < argc) o.dbgWater = std::atoi(argv[++i]);
        else if (a == "--unit-step" && i + 1 < argc) o.dbgStep = std::atoi(argv[++i]);
        else if (a == "--zoom" && i + 1 < argc) {
            const int z = std::atoi(argv[++i]);
            o.zoom = (z < 1) ? 1 : (z > 4 ? 4 : z);
        }
        else if (a == "--fog") o.showFog = true;
        else if (a == "--no-fog") o.noFog = true;
        else if (a == "--no-briefing") o.noBriefing = true;
        else if (a == "--fx-grid") o.fxGrid = true;
        else if (a == "--corpse-demo" && i + 1 < argc) o.corpseDemo = std::atoi(argv[++i]);
        else if (a == "--validate-data") o.validateData = true;
        else if (a == "--fx-demo") o.fxDemo = true;
        else if (a == "--camera" && i + 2 < argc) {
            o.cameraGiven = true;
            o.camX = float(std::atof(argv[++i]));
            o.camY = float(std::atof(argv[++i]));
        }
    }
    return o;
}
