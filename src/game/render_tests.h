// game/render_tests — проверка данных рендера без окна.
//
// Зачем: вода анимируется заменой тайлов 56..60 на кадры 113..127.
// Ошибка в таблице координат (сдвиг на строку) даёт вместо воды
// сплошные зелёные/белые квадраты, и это видно только глазами. Тест
// читает PNG-атлас и проверяет, что каждый кадр воды — не сплошной цвет.
//
// Запуск: blackraven --water-test.
// Зависимости: SDL3 (загрузка PNG), core/json.h, core/tile_rects.h.
#pragma once

#include <string>

#include "core/content.h"

namespace br {

// Выход: 0 — вода корректна, 1 — есть сплошные/битые кадры.
int runWaterTests();

// Проверяет наличие и кратность ширины PNG юнитов, пленных, эффектов и трупов.
int validateAtlases(const Content& content,
                    const std::string& unitsDir = "assets/sprites/units");

// Проверяет PNG-ассеты после отказа от старых форматов:
//   * шрифт wfont.png (128 px шириной, >= 164 глифов, белые чернила);
//   * отсутствие wfont.fnt и w?spr.dat в assets/;
//   * PNG-листы всех наборов тайлов и границы tile_rects.json.
// Выход: 0 — всё в порядке, 1 — есть ошибки.
int runPngAssetsTests(const Content& content, const std::string& fontPath);

}  // namespace br
