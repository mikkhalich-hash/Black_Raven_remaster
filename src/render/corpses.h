// render/corpses — атлас спрайтов трупов.
//
// Трупы лежат в wmisc.dat с начала файла: вид * 64 байта, кадр 32x16.
// Собираем их в одну текстуру, как атлас юнитов, и рисуем поверх карты.
//
// Зависимости: SDL3, core/corpses.h.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/corpses.h"

namespace br {

// Атлас трупов: одна текстура, кадры в ряд.
class CorpseAtlas {
public:
    CorpseAtlas() = default;
    ~CorpseAtlas();

    CorpseAtlas(const CorpseAtlas&) = delete;
    CorpseAtlas& operator=(const CorpseAtlas&) = delete;

    // Собирает атлас из файла спрайтов.
    //
    // Логика:
    //   1. Файл читается целиком (это .dat с однобитными спрайтами).
    //   2. Каждый вид рисуется в свою ячейку: 1 — тело, 0 — фон.
    //   3. Тело белое, чтобы окрашивать при выводе.
    //
    // Вход: ren — рендерер; table — таблица трупов (файл, смещение, размер).
    // Выход: true при успехе.
    bool build(SDL_Renderer* ren, const CorpseTable& table);

    // Освобождает текстуру.
    void destroy();

    SDL_Texture* texture() const { return tex_; }

    // Текстура под вид: обычная 16x16 или отдельная крупная 24x24.
    SDL_Texture* textureFor(const CorpseTable& table, int view) const;

    // Вид рисуется крупным спрайтом (труп катапульты).
    bool isBig(const CorpseTable& table, int view) const;

    // Атлас взят из цветного PNG (не надо тонировать при выводе).
    bool fromPng() const { return fromPng_; }
    bool fromPngFor(const CorpseTable& table, int view) const;
    int width() const { return width_; }
    int height() const { return height_; }

    // Прямоугольник кадра вида в атласе.
    SDL_FRect srcRect(const CorpseTable& table, int view) const;

private:
    SDL_Texture* tex_ = nullptr;      // мелкие трупы, 16x16
    SDL_Texture* texBig_ = nullptr;   // крупный труп, 24x24
    int width_ = 0;
    int height_ = 0;
    int frames_ = 0;
    int bigW_ = 0;
    int bigH_ = 0;
    bool fromPng_ = false;
    bool bigFromPng_ = false;
};

}  // namespace br
