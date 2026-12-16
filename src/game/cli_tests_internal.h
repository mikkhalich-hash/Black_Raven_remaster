// game/cli_tests_internal — общие объявления разнесённых CLI-тестов.
#pragma once

#include <cstdint>

#include "core/content.h"

int run_sound(br::Content& content, std::uint32_t simSeed);
int run_menu(br::Content& content, std::uint32_t simSeed);
int run_settings(br::Content& content, std::uint32_t simSeed);
int run_research_screen(br::Content& content, std::uint32_t simSeed);
int run_end(br::Content& content, std::uint32_t simSeed);
int run_missions(br::Content& content, std::uint32_t simSeed);
int run_debug(br::Content& content, std::uint32_t simSeed);
int run_limits(br::Content& content, std::uint32_t simSeed);
int run_stump(br::Content& content, std::uint32_t simSeed);
int testMineDepletedRadius();
