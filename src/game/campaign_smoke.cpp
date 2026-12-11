// game/campaign_smoke — прогон всех миссий кампании без окна: реализация.
//
// Подробное описание — в game/campaign_smoke.h.
#include "game/campaign_smoke.h"

#include <cctype>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/assets.h"
#include "core/content.h"
#include "core/error.h"
#include "core/level_file.h"
#include "core/map.h"
#include "core/sim.h"
#include "core/sim_world.h"
#include "data/game_content.h"
#include "data/level_json.h"

namespace br {

namespace {

// Тиков по умолчанию. Первая волна ИИ обычно приходит около lev1ST = 150,
// поэтому 600 даёт и экономику, и первый бой, но не превращает ctest в
// многосекундный прогон на каждой миссии.
constexpr int kDefaultTicks = 600;

// Нарушения за прогон одной миссии: считаем все, печатаем первое, чтобы
// вывод не разрастался на сломанной карте.
struct Problems {
    int count = 0;
    std::string first;
};

void note(Problems& p, std::string msg) {
    ++p.count;
    if (p.first.empty()) p.first = std::move(msg);
}

// Инварианты, которые обязаны выполняться на каждом тике.
//
// Проверяем только то, что не зависит от баланса и сценария: координаты
// живых юнитов внутри карты, неотрицательные HP и ресурсы. Победа/поражение
// и число выживших — данные миссии, а не ошибка движка, поэтому их только
// печатаем.
void checkState(const Content& content, const SimState& sim, int tick,
                Problems& p) {
    const int maxX = int(content.map.width) * kCellUnits;
    const int maxY = int(content.map.height) * kCellUnits;
    for (const UnitState& u : sim.units) {
        if (!u.alive) continue;
        if (u.x < 0 || u.x >= maxX || u.y < 0 || u.y >= maxY)
            note(p, "юнит " + std::to_string(u.id) + " вне карты (" +
                        std::to_string(u.x) + "," + std::to_string(u.y) +
                        ") на тике " + std::to_string(tick));
        if (u.hp < 0)
            note(p, "юнит " + std::to_string(u.id) + " с HP " +
                        std::to_string(u.hp) + " на тике " +
                        std::to_string(tick));
    }
    const int kinds = int(content.resources.kinds.size());
    for (std::size_t side = 0; side < sim.pools.size(); ++side)
        for (int kind = 0; kind < kinds; ++kind) {
            const int value = sim.pools[side].amount(int(side), kind);
            if (value < 0)
                note(p, "сторона " + std::to_string(side) + ": ресурс " +
                            std::to_string(kind) + " = " +
                            std::to_string(value) + " на тике " +
                            std::to_string(tick));
        }
}

const char* outcomeName(MissionOutcome outcome) {
    switch (outcome) {
        case MissionOutcome::Win:
            return "победа";
        case MissionOutcome::Lose:
            return "поражение";
        default:
            return "идёт";
    }
}

// Подпись миссии для вывода: «human-3 w103_s1».
std::string missionLabel(const LevelFile& lf) {
    return lf.campaign + "-" + std::to_string(lf.number) + " " + lf.name;
}

// Файлы *.json в каталогах уровней, которые игра не считает уровнями
// (нет секции files/params — например, старые наборы зон и триггеров).
// Печатаем их, чтобы «миссий 32, а файлов 34» не выглядело потерей.
std::vector<std::string> nonLevelFiles(
    const AssetManifest& manifest, const std::vector<LevelFile>& levels) {
    std::set<std::string> known;
    for (const LevelFile& lf : levels) {
        if (lf.path.empty()) continue;
        known.insert(
            std::filesystem::path(lf.path).lexically_normal().string());
    }
    std::vector<std::string> skipped;
    for (const std::string& dir : resolveAssetDirs(manifest, "levels")) {
        std::error_code ec;
        std::filesystem::directory_iterator it(dir, ec);
        if (ec) continue;
        for (; it != std::filesystem::directory_iterator(); ++it) {
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc) || fileEc) continue;
            std::string ext = it->path().extension().string();
            for (char& c : ext)
                c = char(std::tolower(static_cast<unsigned char>(c)));
            if (ext != ".json") continue;
            const std::string full =
                it->path().lexically_normal().string();
            if (known.count(full)) continue;
            skipped.push_back(it->path().filename().string());
        }
    }
    return skipped;
}

}  // namespace

int runCampaignSmoke(const std::string& manifestPath,
                     const std::vector<std::string>& mods, int ticks,
                     std::uint32_t seed) {
    if (ticks <= 0) ticks = kDefaultTicks;

    const auto manifest = loadManifest(manifestPath);
    if (!manifest) {
        std::printf("кампания-смоук: %s\n",
                    formatError(manifest.error()).c_str());
        return 1;
    }
    std::vector<LevelFile> levels;
    const std::string scanErr = data::scanLevels(*manifest, levels);
    if (!scanErr.empty()) {
        std::printf("кампания-смоук: %s\n", scanErr.c_str());
        return 1;
    }
    if (levels.empty()) {
        std::printf("кампания-смоук: в %s нет ни одной миссии\n",
                    manifestPath.c_str());
        return 1;
    }

    std::printf("кампания-смоук: миссий %zu, тиков %d, зерно %u\n",
                levels.size(), ticks, seed);
    const std::vector<std::string> skipped = nonLevelFiles(*manifest, levels);
    if (!skipped.empty()) {
        std::printf("  не уровни (игра их не грузит): ");
        for (std::size_t i = 0; i < skipped.size(); ++i)
            std::printf("%s%s", i ? ", " : "", skipped[i].c_str());
        std::printf("\n");
    }

    int failed = 0;
    for (const LevelFile& lf : levels) {
        const std::string name = missionLabel(lf);
        // Пустой путь — не повод падать: сообщаем и идём дальше, чтобы
        // увидеть все сломанные уровни за один прогон.
        if (lf.path.empty()) {
            std::printf("  %-24s нет пути к файлу уровня\n", name.c_str());
            ++failed;
            continue;
        }

        Content content;
        const std::string loadErr =
            data::loadGameContent(manifestPath, lf.path, content, mods);
        if (!loadErr.empty()) {
            std::printf("  %-24s загрузка: %s\n", name.c_str(),
                        loadErr.c_str());
            ++failed;
            continue;
        }

        SimState sim = initSim(content, seed);
        if (!sim.valid) {
            std::printf("  %-24s симуляция не собралась\n", name.c_str());
            ++failed;
            continue;
        }
        // В игре ИИ ведёт все стороны, кроме игрока; в смоуке — так же,
        // иначе механики миссии (волны, найм, ремонт) не проверяются.
        sim.aiEnabled = 1;

        const std::size_t unitsAtStart = sim.units.size();
        Problems problems;
        std::string lastEvent;
        int ticksRun = 0;
        for (; ticksRun < ticks; ++ticksRun) {
            stepSim(sim, content);
            applyNewBuildings(sim, content);
            applyDestroyedBuildings(sim, content);
            applyFelledTrees(sim, content);
            applyBuiltTiles(sim, content);
            applyRazedWalls(sim, content);
            checkState(content, sim, ticksRun, problems);
            if (!sim.events.empty()) lastEvent = sim.events.back();
            if (sim.outcome != MissionOutcome::None) {
                ++ticksRun;
                break;
            }
        }

        int aliveUnits = 0;
        for (const UnitState& u : sim.units)
            if (u.alive) ++aliveUnits;
        int aliveBuildings = 0;
        for (const BuildingState& b : sim.buildings)
            if (b.alive) ++aliveBuildings;

        std::printf("  %-24s %4d тиков, юнитов %zu→%d, зданий %d, %s%s\n",
                    name.c_str(), ticksRun, unitsAtStart, aliveUnits,
                    aliveBuildings, outcomeName(sim.outcome),
                    problems.count ? "  ОШИБКА" : "  ок");
        if (problems.count) {
            std::printf("      %s (нарушений: %d)\n", problems.first.c_str(),
                        problems.count);
            ++failed;
        }
        // Чем закончилась миссия — по событию, а не по догадке: так видно,
        // сработал ли триггер победы/поражения или просто кончились тики.
        if (sim.outcome != MissionOutcome::None && !lastEvent.empty())
            std::printf("      исход: %s\n", lastEvent.c_str());
    }

    std::printf("кампания-смоук: миссий %zu, ошибок %d\n", levels.size(),
                failed);
    return failed == 0 ? 0 : 1;
}

}  // namespace br
