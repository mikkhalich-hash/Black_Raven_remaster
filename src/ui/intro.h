// ui/intro — проигрыватель оригинального вступительного ролика.
//
// Показывает сцены WANI2..WANIJ с таймингами ZX, титрами WFLICTXT.DAT
// и музыкой FORGIVME.
//
// Зависимости: SDL3, render/font.h, render/audio.h.
#pragma once

#include <SDL3/SDL.h>

#include "core/assets.h"
#include "render/audio.h"
#include "render/font.h"

namespace br {

// Запускает вступление.
//
// Управление:
//   Space / Enter / ЛКМ / вправо — следующая сцена;
//   Esc / ПКМ / закрытие окна — выход в меню.
void runIntro(SDL_Renderer* ren, br::FontAtlas& font, br::MusicPlayer& music,
              bool musicEnabled, const AssetManifest* manifest = nullptr);

// Финальный ролик победы после последней миссии.
// isKung == false — люди (WANIU/V/W + crow_h), true — кунги (WANIX/Y/Z + crow_k).
void runFinale(SDL_Renderer* ren, br::FontAtlas& font, br::MusicPlayer& music,
               bool musicEnabled, bool isKung,
               const AssetManifest* manifest = nullptr);

}  // namespace br
