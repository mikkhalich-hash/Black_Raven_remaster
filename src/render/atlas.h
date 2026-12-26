// render/atlas — атлас тайлов как текстура SDL.
//
// Тайлы — только PNG-лист 256×576 (16 тайлов в ряд, 16×16 пикселей),
// который берётся как есть из sprites/tiles/w?land.png. Координаты тайлов
// в листе задаёт tile_rects.json (core/tile_rects.h). Старые 1-битные
// w?spr.dat больше не поддерживаются — они архивированы 2026-12-13.
//
// Текстура используется и игрой, и редактором: одна и та же картинка
// тайла во всех местах.
//
// Зависимости: SDL3, core/tile_rects.h, core/map.h (kTileSide).
// Потокобезопасность: не требуется — работа в потоке отрисовки.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>

#include "core/tile_animations.h"
#include "core/tile_rects.h"

namespace br {

// Атлас тайлов.
class TileAtlas {
public:
    static constexpr int kTilePx = 16;   // сторона тайла в пикселях
    static constexpr int kCols = 16;     // тайлов в ряду листа

    TileAtlas() = default;
    ~TileAtlas();

    TileAtlas(const TileAtlas&) = delete;
    TileAtlas& operator=(const TileAtlas&) = delete;

    // Изменение владельца текстуры без пересборки (нужно редактору при
    // открытии другой карты: атомарно заменить готовый атлас).
    TileAtlas(TileAtlas&& other) noexcept;
    TileAtlas& operator=(TileAtlas&& other) noexcept;

    // Собирает атлас из готового PNG-листа (256×576, как W?LAND).
    //
    // Логика:
    //   1. PNG читается через SDL_LoadPNG; ширина обязана быть 256.
    //   2. Высота сверяется с максимальным низом прямоугольников из rects:
    //      источников вне текстуры быть не должно.
    //   3. Текстура создаётся с NEAREST, чтобы при зуме пиксели были чёткими.
    //
    // Вход: ren — рендерер; png — путь к листу; rects — координаты тайлов.
    // Выход: true при успехе; false при ошибке файла, размера или SDL.
    bool build(SDL_Renderer* ren, const std::string& png,
               const TileRects& rects,
               const TileAnimations* animations = nullptr,
               const std::string& tilesetId = {});

    // Возвращает область тайла в атласе.
    //
    // Вход: tile — номер тайла (0..count()-1).
    // Выход: прямоугольник-источник для SDL_RenderTexture; при неизвестном
    //   тайле или пустой записи — пустой прямоугольник (ничего не рисуется).
    SDL_FRect srcRect(int tile) const;
    // Текущий кадр анимации для номера, хранящегося в карте. Если анимации
    // нет — возвращает tile. Время в миллисекундах, общее для игры и редактора.
    int animatedTile(int tile, std::uint64_t timeMs) const;

    // Текстура атласа; nullptr, если build не вызывался или не удался.
    SDL_Texture* texture() const { return tex_; }

    // Число тайлов в загруженном атласе.
    int count() const { return count_; }

    // Освобождает текстуру. Вызывать до уничтожения рендерера.
    void destroy();

private:
    SDL_Texture* tex_ = nullptr;
    int count_ = 0;
    TileRects rects_;
    TileAnimations animations_;
    std::string tilesetId_;
};

}  // namespace br
