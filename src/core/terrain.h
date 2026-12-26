// core/terrain — типы местности: смысл, цвета и проходимость из terrain.json.
//
// В коде нет ни таблицы цветов, ни правила проходимости: всё приходит из
// данных. Файл готовит port/tools/gen_terrain_json.py по таблице смыслов
// (WLAND.CPP) и правилу проходимости (WLIB1A.A80, setMAP).
//
// Зависимости: core/json.h, <cstdint>, <string>, <vector>.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

#include "core/color.h"

namespace br {

// Один диапазон номеров тайлов с общим смыслом, цветом и проходимостью.
struct TerrainRange {
    int from = 0;         // первая клетка диапазона включительно
    int to = 0;           // последняя клетка включительно
    std::string kind;     // машинное имя: grass, water, forest, hut...
    std::string name;     // подпись по-русски
    std::uint32_t ink = 0;    // цвет «чернил», 0xRRGGBB
    std::uint32_t paper = 0;  // цвет «бумаги», 0xRRGGBB
    bool passable = false;    // можно ли пройти по этой местности
    // Необязательные метаданные редактора карт. Если hasPalette == false,
    // используется историческое правило палитры (см. editor/operations).
    bool hasPalette = false;
    bool palette = true;
    std::string paletteGroup;
};

// Все данные о местности.
struct TerrainData {
    std::vector<TerrainRange> ranges;   // отсортированы по from
    // Точечные переопределения (from == to == tile). Имеют приоритет над
    // ranges; порядок не обязан быть отсортированным.
    std::vector<TerrainRange> overrides;
    bool defaultPassable = false;       // для тайлов вне всех диапазонов
    int goMax = 0;                      // справочно: порог из оригинала
};

// Читает terrain.json.
//
// Логика:
//   1. Файл разбирается JSON-парсером ядра.
//   2. Читаются диапазоны: границы, цвета (#RRGGBB), признак проходимости.
//   3. Проверяется, что диапазоны не пересекаются и границы разумны.
//
// Вход: path — путь к terrain.json; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки с номером диапазона.
// Побочные эффекты: заполняет out.
[[nodiscard]] tl::expected<TerrainData, LoadError> loadTerrain(
    const std::string& path);


// Диапазон, к которому относится номер тайла.
//
// Вход: data — загруженные данные; tile — номер тайла.
// Выход: указатель на диапазон или nullptr, если номер вне всех диапазонов.
const TerrainRange* terrainFor(const TerrainData& data, int tile);

// Проходима ли клетка с таким номером тайла.
//
// Вход: data — загруженные данные; tile — номер тайла из карты.
// Выход: true, если можно пройти; для тайлов вне диапазонов —
//        data.defaultPassable.
// Ошибки: не сообщаются.
bool tilePassable(const TerrainData& data, int tile);

// Подставляет анимированный тайл для текущей фазы.
//
// Логика (из WMAPPER2.CPP, draw_qu): базовые тайлы воды 56..60 заменяются
// на кадры 113..127; каждая фаза сдвигает номер на 5.
//
// Вход: tile — номер тайла; phase — фаза анимации (приводится по модулю 3);
//       waterFrom/waterTo — границы базовых тайлов воды из данных
//       (в оригинале 56..60).
// Выход: номер тайла для отрисовки; для прочих тайлов возвращается tile.
int terrainAnimatedTile(int tile, int phase, int waterFrom = 56, int waterTo = 60);

// Число фаз анимации воды: базовая 56..60 + три набора кадров 113..127.
constexpr int kWaterPhases = 4;

// Разбирает цвет вида "#RRGGBB" — реализация в core/color.h.

}  // namespace br
