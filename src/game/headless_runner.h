// game/headless_runner — режимы без главного цикла.
//
// Сюда вынесены проверки, которым не нужен интерактивный игровой цикл:
//   * --sim-test и --headless — детерминизм симуляции и прогон тиков;
//   * --move-test — движение юнита через карту;
//   * --fx / --fx-unit / --music-test — проигрывание звука и выход.
//
// Каждая функция возвращает код выхода, либо -1, если соответствующий
// режим не запрошен (тогда вызывающий продолжает обычную игру).
//
// Зависимости: game/cli_options.h, core (sim, content, rules), render/audio.
// Потокобезопасность: не требуется.
#pragma once

#include <string>
#include <vector>

#include "core/content.h"
#include "core/rules.h"
#include "game/cli_options.h"
#include "render/audio.h"

// Запускает автономные проверки симуляции (sim/headless/move).
//
// Вход: opts; content — данные; manifestPath — assets/manifest.json: нужен
//   режимам, которые грузят уровни заново (--campaign-smoke).
// Выход: код выхода 0/1, либо -1, если ни один из режимов не запрошен.
int runHeadlessMode(const LaunchOptions& opts, br::Content& content,
                    const std::string& manifestPath);

// Запускает аудио-проверки (fx/fx-unit/music-test) и выходит.
//
// Вход: opts; music — проигрыватель; rules — для поиска звука юнита;
//   trackFiles — зарегистрированные треки.
// Выход: код выхода 0, либо -1, если ни один из режимов не запрошен.
int runAudioTestMode(const LaunchOptions& opts, br::MusicPlayer& music,
                     const br::Rules& rules,
                     const std::vector<std::string>& trackFiles);
