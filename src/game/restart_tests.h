// game/restart_tests — проверка полного сброса карты при рестарте миссии.
#pragma once

#include <cstdint>

#include "core/content.h"

namespace br {

// Загружает уровень/карту, мутирует content.map.tiles событиями симуляции
// (пни, дороги, постройки, руины), затем перезагружает content с диска —
// как «Начать с начала». Проверяет, что карта, здания и юниты вернулись
// к исходному состоянию, и что путь карты сохраняется в сейве.
//
// Вход: content (не используется, кроме манифеста); simSeed.
// Выход: 0 — успех, 1 — есть ошибки.
int runRestartMapResetTests(Content& content, std::uint32_t simSeed);

}  // namespace br
