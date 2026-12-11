// render/atlas — атлас тайлов как текстура SDL.
//
// Ядро отдаёт битовые маски тайлов (core/tileset.h) и цвета по типам
// местности (core/terrain.h). Этот слой собирает из них одну текстуру:
// 16 тайлов в ряд, 16×16 пикселей каждый, цвет пикселя — чернила или бумага.
//
// Текстура затем используется и игрой, и редактором: одна и та же картинка
// тайла во всех местах.
//
// Зависимости: SDL3, core/tileset.h, core/terrain.h.
// Потокобезопасность: не требуется — работа в потоке отрисовки.
#pragma once

#include <SDL3/SDL.h>

#include <string>

#include "core/terrain.h"
#include "core/tile_rects.h"
#include "core/tileset.h"

namespace br {

// Атлас тайлов.
class TileAtlas {
public:
    static constexpr int kTilePx = 16;   // сторона тайла в пикселях
    static constexpr int kCols = 16;     // тайлов в ряду

    TileAtlas() = default;
    ~TileAtlas();

    TileAtlas(const TileAtlas&) = delete;
    TileAtlas& operator=(const TileAtlas&) = delete;

    // Собирает текстуру из набора тайлов.
    //
    // Логика:
    //   1. Считается число рядов: ceil(count / 16).
    //   2. Создаётся поверхность RGBA нужного размера.
    //   3. Для каждого тайла и каждого пикселя берётся цвет: бит 1 —
    //      чернила, бит 0 — бумага. При colorize=true цвета берутся из
    //      диапазона местности, иначе рисуется монохромно и инвертировано:
    //      чёрным по белому (белая бумага, чёрные чернила).
    //   4. Поверхность загружается в текстуру с фильтром NEAREST, чтобы
    //      при зуме пиксели оставались чёткими.
    //
    // Вход:
    //   ren — рендерер SDL; tiles — уже прочитанный набор тайлов;
    //   terrain — цвета по диапазонам; colorize — раскрашивать ли тайлы
    //   (по умолчанию нет: тайлы рисуются монохромно).
    // Выход:
    //   true при успехе; false при ошибке SDL (текст в SDL_GetError).
    // Побочные эффекты: создаёт текстуру, предыдущая освобождается.
    bool build(SDL_Renderer* ren, const Tileset& tiles, const TerrainData& terrain,
               bool colorize = false);

    // Собирает атлас из готового цветного PNG (лист 256x576, как W?LAND).
    //
    // Вход: ren — рендерер; png — путь к PNG; rects — координаты тайлов.
    // Выход: true при успехе.
    bool buildColor(SDL_Renderer* ren, const std::string& png,
                    const TileRects& rects);

    // Возвращает область тайла в атласе.
    //
    // Вход: tile — номер тайла 0..384 (в PNG-атласе — до count()-1).
    // Выход: прямоугольник-источник для SDL_RenderTexture; при выходе за
    //   границы — прямоугольник тайла 0.
    SDL_FRect srcRect(int tile) const;

    // Текстура атласа; nullptr, если build не вызывался или не удался.
    SDL_Texture* texture() const { return tex_; }

    // Атлас собран из цветного PNG, а не из 1-битных тайлов.
    bool fromPng() const { return fromPng_; }

    // Число тайлов в загруженном атласе.
    int count() const { return count_; }

    // Освобождает текстуру. Вызывать до уничтожения рендерера.
    void destroy();

private:
    SDL_Texture* tex_ = nullptr;
    int rows_ = 0;
    int count_ = 0;
    bool fromPng_ = false;
    TileRects rects_;   // для цветного листа
};

}  // namespace br
