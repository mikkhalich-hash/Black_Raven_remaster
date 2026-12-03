// render/effects — атлас спрайтов эффектов и снарядов.
//
// Собирает одну текстуру из EffectsData: спрайты идут в ряд, кадры каждого
// подряд. Источник — цветной PNG (assets/sprites/effects/effects.png), если он
// есть, иначе .dat (wmisc.dat) с белым телом.
//
// Зависимости: SDL3, core/effects.h.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/effects.h"

namespace br {

// Атлас эффектов.
class EffectAtlas {
public:
    EffectAtlas() = default;
    ~EffectAtlas();

    EffectAtlas(const EffectAtlas&) = delete;
    EffectAtlas& operator=(const EffectAtlas&) = delete;

    // Собирает текстуру.
    //
    // Вход: ren; data. Спрайты берутся из своих PNG (если есть).
    // Выход: true при успехе.
    bool build(SDL_Renderer* ren, const EffectsData& data);

    void destroy();

    SDL_Texture* texture() const { return tex_; }
    bool valid() const { return tex_ != nullptr; }
    bool fromPng() const { return fromPng_; }

    // Область кадра в атласе.
    SDL_FRect srcRect(const EffectsData& data, int spriteIndex, int frame) const;

private:
    SDL_Texture* tex_ = nullptr;
    bool fromPng_ = false;
    std::vector<int> xoff_;   // смещение спрайта по x
    int width_ = 0;
    int height_ = 0;
};

}  // namespace br
