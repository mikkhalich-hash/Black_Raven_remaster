// game/core_tests — аудит ядра: JSON, бой, экономика, миссии и лимиты.
//
// Регрессии из аудита модулей:
//   * \uXXXX с кириллицей и суррогатной парой должен давать UTF-8;
//   * групповые приказы: обход/ожидание у стоящих союзников своей группы
//     союзником (иначе два отряда встают в одну клетку);
//   * vision юнита обязан быть sight + 2 (иначе ближний бой слепой);
//   * ветка development не должна упираться в жёсткий лимит 3.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

int runCoreTests(Content& content, std::uint32_t simSeed, int shard = -1);

// Паритет loadManifest: старая (out& + string) и новая
// (tl::expected<AssetManifest, LoadError>) сигнатуры дают одинаковый
// статус и одинаковые поля на реальных и синтетических манифестах.
int runManifestParity();

// То же для loadBuildingMenus.
int runBuildingMenuParity();

// То же для loadUnitMenu.
int runUnitMenuParity();

// То же для loadEffects.
int runEffectsParity();

// То же для loadCorpses.
int runCorpsesParity();

// То же для loadSounds.
int runSoundsParity();

// То же для loadContent (hybrid: 6 migrated + 13 string-based).
int runContentParity();

// Паритеты primitive-загрузчиков.
int runTasksParity();
int runTerrainParity();
int runPrimitivesParity();

// Golden-проверки реальных ассетов и кодов ошибок.
int runGoldenLoaders();

}  // namespace br
