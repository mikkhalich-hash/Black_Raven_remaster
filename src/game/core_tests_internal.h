// game/core_tests_internal — общий раннер и объявления секций аудита ядра.
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <utility>

#include "core/content.h"

namespace br {

struct CoreTestRunner {
    int fails = 0;

    void check(const std::string& what, bool ok) {
        std::printf("  %-56s %s\n", what.c_str(), ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    }
};

inline std::filesystem::path utf8Path(const std::string& s) {
    return std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(s.c_str())));
}

struct TempPathGuard {
    std::string path;
    bool recursive = false;

    explicit TempPathGuard(std::string p, bool rec = false)
        : path(std::move(p)), recursive(rec) {}

    ~TempPathGuard() {
        std::error_code ec;
        const std::filesystem::path fsPath = utf8Path(path);
        if (recursive)
            std::filesystem::remove_all(fsPath, ec);
        else
            std::filesystem::remove(fsPath, ec);
    }

    TempPathGuard(const TempPathGuard&) = delete;
    TempPathGuard& operator=(const TempPathGuard&) = delete;
};
void runCoreDataTests(Content& content, std::uint32_t simSeed,
                      CoreTestRunner& r);
void runCoreEconomyTests(Content& content, std::uint32_t simSeed,
                         CoreTestRunner& r);
void runCoreProductionTests(Content& content, std::uint32_t simSeed,
                            CoreTestRunner& r);
void runCoreCombatTests(Content& content, std::uint32_t simSeed,
                         CoreTestRunner& r, int shard = -1);
void runCoreSquadTests(Content& content, std::uint32_t simSeed,
                       CoreTestRunner& r, int shard = -1);
void runCoreMissionTests(Content& content, std::uint32_t simSeed,
                         CoreTestRunner& r);

}  // namespace br
