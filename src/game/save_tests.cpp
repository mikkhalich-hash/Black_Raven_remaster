// game/save_tests — проверка сохранения/загрузки JSON и CRC32.
#include "game/save_tests.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "core/sim.h"
#include "data/savegame.h"

namespace br {

namespace {

std::string readFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    std::string text;
    char buf[4096];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    std::fclose(f);
    return text;
}

bool writeFile(const std::string& path, const std::string& text) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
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
