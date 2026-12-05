// ui/research — экран исследований.
//
// Показывает 7 веток из tech.json: название, текущий/предельный уровень,
// цену и время следующего уровня, ход исследования. Кнопки «Изучить» и
// «Закрыть»; управление мышью и клавиатурой.
//
// Оформление в стиле оригинала: чёрный фон, жёлтый заголовок, выбранная
// строка — жёлтая плашка с чёрным текстом.
//
// Зависимости: SDL3, core/content.h, render/font.h.
#pragma once

#include <SDL3/SDL.h>

#include <vector>

#include "core/content.h"
#include "core/sim.h"
#include "render/font.h"

namespace br {

// Прямоугольники строк (одна раскладка для отрисовки и мыши).
std::vector<SDL_FRect> researchRowRects();

// Кнопки внизу.
SDL_FRect researchStudyRect();
SDL_FRect researchCloseRect();

// Рисует экран исследований.
//
// Вход: ren; font; sim; content; side — сторона игрока; sel — выбранная строка.
void drawResearch(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
                  const br::Content& content, int side, int sel);

// Экран исследований: цикл до Esc/Tab/«Закрыть».
//
// Вход: ren; font; sim (может меняться: запуск исследования); content; side.
// Выход: true, если запускалось исследование.
bool runResearch(SDL_Renderer* ren, br::FontAtlas& font, br::SimState& sim,
                 const br::Content& content, int side);

}  // namespace br
