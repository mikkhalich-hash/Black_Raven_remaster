// core/tile_animations — data-driven анимации тайлов из tile_animations.json.
//
// Анимация принадлежит набору тайлов. В карте хранится только базовый
// номер; кадр выбирается по времени в миллисекундах. Загрузчик проверяет
// структуру, Content дополнительно сверяет кадры с tile_rects текущего набора.
//
// Зависимости: core/json.h (через .cpp), core/tile_rects.h, core/error.h.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/error.h"
#include "core/expected.h"
#include "core/tile_rects.h"

namespace br {

struct TileAnimation {
    int base = 0;                  // номер тайла, который хранится в карте
    std::vector<int> frames;       // порядок показа, включает base
    int frameMs = 200;             // длительность кадра, миллисекунды
    bool loop = true;
};

struct TileAnimations {
    // Пары «id набора -> анимации». Порядок наборов не важен.
    std::vector<std::pair<std::string, std::vector<TileAnimation>>> sets;

    const TileAnimation* find(const std::string& tilesetId, int base) const;
    int frameFor(const std::string& tilesetId, int base,
                 std::uint64_t timeMs) const;
    // true для кадра, который не является базой собственной анимации.
    bool isAnimationFrame(const std::string& tilesetId, int tile) const;
    bool empty() const { return sets.empty(); }
};

// Читает tile_animations.json. Неизвестные наборы сохраняются как есть:
// редактор ресурсов работает со всеми наборами, а Content проверяет
// прямоугольники только для текущего.
[[nodiscard]] tl::expected<TileAnimations, LoadError> loadTileAnimations(
    const std::string& path);

// Проверяет, что все базовые тайлы и кадры существуют в TileRects набора.
// Возвращает false и заполняет error (текст без префикса пути).
bool validateTileAnimations(const TileAnimations& animations,
                            const std::string& tilesetId,
                            const TileRects& rects, std::string& error);

}  // namespace br
