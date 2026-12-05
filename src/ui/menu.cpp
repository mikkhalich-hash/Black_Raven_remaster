// ui/menu — экраны меню: реализация.
//
// Подробное описание — в ui/menu.h.
//
// Зависимости: SDL3, render/font.h.
#include "ui/menu.h"

#include "game/camera.h"

namespace br {

namespace {

constexpr float kRowW = 320.0f;
constexpr float kRowH = 26.0f;
constexpr float kRowGap = 6.0f;

// Пункты меню паузы (порядок = индекс выбора).
const char* const kPauseLabels[6] = {"Продолжить", "Задание", "Музыка",
                                     "Настройки", "В главное меню",
                                     "Выход из игры"};

// Попадает ли точка в прямоугольник.
bool inside(const SDL_FRect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

}  // namespace

std::vector<SDL_FRect> menuRects(std::size_t count) {
    std::vector<SDL_FRect> rects;
    const float totalH = float(count) * (kRowH + kRowGap);
    float y = float(kHeight) * 0.5f - totalH / 2.0f + 20.0f;
    for (std::size_t i = 0; i < count; ++i) {
        rects.push_back(
            SDL_FRect{(float(kWidth) - kRowW) / 2.0f, y, kRowW, kRowH});
        y += kRowH + kRowGap;
    }
    return rects;
}

std::vector<SDL_FRect> drawMenu(SDL_Renderer* ren, br::FontAtlas& font,
                                const std::string& title,
                                const std::string& subtitle,
                                const std::vector<MenuItem>& items, int selected,
                                bool overlay) {
    // Фон: отдельный экран — чёрная заливка, пауза — затемнение.
    if (overlay) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 190);
        const SDL_FRect full{0.0f, 0.0f, float(kWidth), float(kHeight)};
        SDL_RenderFillRect(ren, &full);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    } else {
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
    }

    // Заголовок: жёлтый, как в оригинале.
    const int titleScale = 2;
    const int tw = font.textWidth(title, titleScale);
    font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, float(kHeight) * 0.18f,
              titleScale, title, SDL_Color{255, 220, 60, 255});

    std::string sub = subtitle;
    for (char& c : sub)
        if (c == '_') c = ' ';
    if (!sub.empty()) {
        const int sw = font.textWidth(sub, 1);
        font.draw(ren, (float(kWidth) - float(sw)) / 2.0f,
                  float(kHeight) * 0.18f + 34.0f, 1, sub,
                  SDL_Color{180, 180, 180, 255});
    }

    // Пункты: выбранный инвертирован (жёлтый фон, чёрный текст).
    const std::vector<SDL_FRect> rects = menuRects(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const SDL_FRect& row = rects[i];
        const bool sel = int(i) == selected;
        if (sel) {
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderFillRect(ren, &row);
        }
        const SDL_Color color =
            !items[i].enabled
                ? SDL_Color{90, 90, 90, 255}
                : (sel ? SDL_Color{0, 0, 0, 255} : SDL_Color{230, 230, 230, 255});
        const int lw = font.textWidth(items[i].label, 1);
        font.draw(ren, row.x + (kRowW - float(lw)) / 2.0f,
                  row.y + (kRowH - 8.0f) / 2.0f, 1, items[i].label, color);
    }
    return rects;
}

int runMenu(SDL_Renderer* ren, br::FontAtlas& font, const std::string& title,
            const std::string& subtitle, const std::vector<MenuItem>& items,
            bool allowEsc) {
    if (items.empty()) return -1;
    int sel = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].enabled) {
            sel = int(i);
            break;
        }

    bool running = true;
    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return -1;
            if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                const int n = int(items.size());
                if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    for (int k = 1; k <= n; ++k) {
                        const int c = (sel - k + n * 2) % n;
                        if (items[std::size_t(c)].enabled) { sel = c; break; }
                    }
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    for (int k = 1; k <= n; ++k) {
                        const int c = (sel + k) % n;
                        if (items[std::size_t(c)].enabled) { sel = c; break; }
                    }
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    if (items[std::size_t(sel)].enabled) {
                        std::printf("меню: выбран пункт %d\n", sel);
                        return sel;
                    }
                } else if (sc == SDL_SCANCODE_ESCAPE && allowEsc) {
                    return -1;
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                const std::vector<SDL_FRect> rs = menuRects(items.size());
                for (std::size_t i = 0; i < rs.size(); ++i)
                    if (items[i].enabled &&
                        inside(rs[i], ev.motion.x, ev.motion.y))
                        sel = int(i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                const std::vector<SDL_FRect> rs = menuRects(items.size());
                for (std::size_t i = 0; i < rs.size(); ++i)
                    if (items[i].enabled &&
                        inside(rs[i], ev.button.x, ev.button.y)) {
                        std::printf("меню: клик по пункту %zu\n", i);
                        return int(i);
                    }
            }
        }

        drawMenu(ren, font, title, subtitle, items, sel);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return -1;
}

PauseResult PauseMenu::handleEvent(const SDL_Event& ev) {
    if (!visible_) return PauseResult::None;
    const int n = 6;
    // В меню паузы 6 пунктов; раскладка по умолчанию должна совпадать.
    const std::vector<SDL_FRect> rs = rects_.empty() ? menuRects(n) : rects_;

    if (ev.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Scancode sc = ev.key.scancode;
        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W)
            sel_ = (sel_ + n - 1) % n;
        else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S)
            sel_ = (sel_ + 1) % n;
        else if (sc == SDL_SCANCODE_ESCAPE)
            return PauseResult::Resume;
        else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
                 sc == SDL_SCANCODE_SPACE) {
            return sel_ == 0 ? PauseResult::Resume
                   : sel_ == 1 ? PauseResult::Briefing
                   : sel_ == 2 ? PauseResult::Music
                   : sel_ == 3 ? PauseResult::Settings
                   : sel_ == 4 ? PauseResult::MainMenu
                               : PauseResult::Quit;
        }
    } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        for (std::size_t i = 0; i < rs.size(); ++i)
            if (inside(rs[i], ev.motion.x, ev.motion.y)) sel_ = int(i);
    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               ev.button.button == SDL_BUTTON_LEFT) {
        for (std::size_t i = 0; i < rs.size(); ++i) {
            if (!inside(rs[i], ev.button.x, ev.button.y)) continue;
            sel_ = int(i);
            return sel_ == 0 ? PauseResult::Resume
                   : sel_ == 1 ? PauseResult::Briefing
                   : sel_ == 2 ? PauseResult::Music
                   : sel_ == 3 ? PauseResult::Settings
                   : sel_ == 4 ? PauseResult::MainMenu
                               : PauseResult::Quit;
        }
    }
    return PauseResult::None;
}

void PauseMenu::draw(SDL_Renderer* ren, br::FontAtlas& font,
                     const std::string& mission) {
    if (!visible_) return;
    std::vector<MenuItem> items;
    for (const char* label : kPauseLabels) items.push_back(MenuItem{label, true});
    rects_ = drawMenu(ren, font, "ПАУЗА", mission, items, sel_, true);
}


EndResult EndMenu::handleEvent(const SDL_Event& ev) {
    if (!visible_) return EndResult::None;
    const int n = hasNext_ ? 4 : 3;
    const std::vector<SDL_FRect> rs =
        rects_.empty() ? menuRects(std::size_t(n)) : rects_;

    auto resultAt = [&](int i) {
        if (hasNext_) {
            if (i == 0) return EndResult::NextMission;
            if (i == 1) return EndResult::Restart;
            if (i == 2) return EndResult::MainMenu;
            return EndResult::Quit;
        }
        if (i == 0) return EndResult::Restart;
        if (i == 1) return EndResult::MainMenu;
        return EndResult::Quit;
    };

    if (ev.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Scancode sc = ev.key.scancode;
        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W)
            sel_ = (sel_ + n - 1) % n;
        else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S)
            sel_ = (sel_ + 1) % n;
        else if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
                 sc == SDL_SCANCODE_SPACE)
            return resultAt(sel_);
    } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        for (std::size_t i = 0; i < rs.size(); ++i)
            if (inside(rs[i], ev.motion.x, ev.motion.y)) sel_ = int(i);
    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               ev.button.button == SDL_BUTTON_LEFT) {
        for (std::size_t i = 0; i < rs.size(); ++i) {
            if (!inside(rs[i], ev.button.x, ev.button.y)) continue;
            sel_ = int(i);
            return resultAt(sel_);
        }
    }
    return EndResult::None;
}

void EndMenu::draw(SDL_Renderer* ren, br::FontAtlas& font,
                   const std::string& mission) {
    if (!visible_) return;
    std::vector<MenuItem> items;
    if (hasNext_) items.push_back({"Следующая миссия"});
    items.push_back({"Заново"});
    items.push_back({"В главное меню"});
    items.push_back({"Выход из игры"});
    rects_ = drawMenu(ren, font, win_ ? "ПОБЕДА" : "ПОРАЖЕНИЕ", mission,
                      items, sel_, true);
}

}  // namespace br
