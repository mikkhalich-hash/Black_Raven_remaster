// ui/menu — экраны меню: реализация.
//
// Подробное описание — в ui/menu.h.
//
// Зависимости: SDL3, render/font.h.
#include "ui/ui_config.h"
#include "ui/menu.h"

#include <algorithm>
#include <string>
#include <vector>


namespace br {

namespace {

constexpr float kRowW = 380.0f;
constexpr float kRowH = 26.0f;
constexpr float kRowGap = 6.0f;

// Пункты меню паузы (порядок = индекс выбора).
const char* const kPauseLabels[10] = {
    "Продолжить",      "Начать с начала", "Сохранить игру",
    "Загрузить игру",  "Задание",         "Музыка",
    "Настройки",       "Настройки поведения", "В главное меню",
    "Выход из игры"};

// Попадает ли точка в прямоугольник.
bool inside(const SDL_FRect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

// Квадратная кнопка удаления справа от строки.
SDL_FRect menuDeleteRect(const SDL_FRect& row) {
    return SDL_FRect{row.x + row.w - 28.0f, row.y + 3.0f, 22.0f,
                     row.h - 6.0f};
}

void drawDeleteCross(SDL_Renderer* ren, const SDL_FRect& r, bool enabled) {
    SDL_SetRenderDrawColor(ren, enabled ? 170 : 80, enabled ? 45 : 80,
                           enabled ? 45 : 80, 255);
    SDL_RenderFillRect(ren, &r);
    SDL_SetRenderDrawColor(ren, enabled ? 255 : 120, enabled ? 230 : 120,
                           enabled ? 220 : 120, 255);
    SDL_RenderRect(ren, &r);
    const float pad = 5.0f;
    SDL_RenderLine(ren, r.x + pad, r.y + pad, r.x + r.w - pad,
                   r.y + r.h - pad);
    SDL_RenderLine(ren, r.x + r.w - pad, r.y + pad, r.x + pad,
                   r.y + r.h - pad);
}

}  // namespace

void showSplashScreen(SDL_Renderer* ren, const std::string& imagePath,
                      int durationMs) {
    if (!ren || imagePath.empty()) return;
    SDL_Surface* surf = SDL_LoadPNG(imagePath.c_str());
    if (!surf) surf = SDL_LoadBMP(imagePath.c_str());
    if (!surf) return;

    const float aspect =
        (surf->h > 0) ? float(surf->w) / float(surf->h) : (4.0f / 3.0f);
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, surf);
    SDL_DestroySurface(surf);
    if (!tex) return;
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    const Uint64 startMs = SDL_GetTicks();
    bool wait = true;
    while (wait) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT ||
                ev.type == SDL_EVENT_KEY_DOWN ||
                ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                wait = false;
        }
        if (durationMs >= 0 &&
            int(SDL_GetTicks() - startMs) >= durationMs)
            break;

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);

        float dstH = float(kHeight);
        float dstW = dstH * aspect;
        if (dstW > float(kWidth)) {
            dstW = float(kWidth);
            dstH = dstW / aspect;
        }
        const SDL_FRect dst{(float(kWidth) - dstW) * 0.5f,
                            (float(kHeight) - dstH) * 0.5f, dstW, dstH};
        SDL_RenderTexture(ren, tex, nullptr, &dst);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    SDL_DestroyTexture(tex);
}

std::vector<SDL_FRect> menuRectsW(std::size_t count, float rowW) {
    std::vector<SDL_FRect> rects;
    const float totalH = float(count) * (kRowH + kRowGap);
    float y = float(kHeight) * 0.5f - totalH / 2.0f + 20.0f;
    for (std::size_t i = 0; i < count; ++i) {
        rects.push_back(
            SDL_FRect{(float(kWidth) - rowW) / 2.0f, y, rowW, kRowH});
        y += kRowH + kRowGap;
    }
    return rects;
}

// Метрики списка: ширина строки под самую длинную подпись и её масштаб.
// Иначе у выбранного пункта чёрный текст выходит за жёлтую плашку и
// становится невидимым на чёрном фоне (длинные названия слотов сохранения).
struct MenuMetrics {
    int itemScale = 2;
    float rowW = kRowW;
};

MenuMetrics menuMetrics(const br::FontAtlas& font,
                        const std::vector<MenuItem>& items, bool retro) {
    auto widestAt = [&](int scale) {
        int w = 0;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const std::string line =
                retro ? (std::to_string(i + 1) + " " + items[i].label)
                      : items[i].label;
            w = std::max(w, font.textWidth(line, scale));
        }
        return float(w);
    };
    MenuMetrics m;
    const float limit = std::max(160.0f, float(kWidth) - 16.0f);
    bool anyDeletable = false;
    for (const MenuItem& item : items)
        if (item.deletable) anyDeletable = true;
    m.itemScale = 2;
    float textW = widestAt(m.itemScale);
    if (textW + 24.0f > limit) {
        m.itemScale = 1;
        textW = widestAt(m.itemScale);
    }
    const float pad = anyDeletable ? 56.0f : 24.0f;
    m.rowW = std::clamp(textW + pad, kRowW, limit);
    return m;
}

std::vector<SDL_FRect> menuRects(std::size_t count) {
    return menuRectsW(count, kRowW);
}

std::vector<SDL_FRect> drawMenu(SDL_Renderer* ren, br::FontAtlas& font,
                                const std::string& title,
                                const std::string& subtitle,
                                const std::vector<MenuItem>& items, int selected,
                                bool overlay, bool retroWindow) {
    // Фон: отдельный экран — чёрная заливка, пауза — затемнение.
    if (overlay) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, retroWindow ? 95 : 190);
        const SDL_FRect full{0.0f, 0.0f, float(kWidth), float(kHeight)};
        SDL_RenderFillRect(ren, &full);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    } else {
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
    }

    // Заголовок: жёлтый, как в оригинале.
    const int titleScale = retroWindow ? 3 : 2;
    const int tw = font.textWidth(title, titleScale);
    const float titleX = (float(kWidth) - float(tw)) / 2.0f;
    const float titleY = float(kHeight) * 0.14f;
    if (retroWindow) {
        font.draw(ren, titleX + 3.0f, titleY + 3.0f, titleScale, title,
                  SDL_Color{0, 0, 0, 255});
    }
    font.draw(ren, titleX, titleY, titleScale, title,
              SDL_Color{255, 220, 60, 255});

    std::string sub = subtitle;
    for (char& c : sub)
        if (c == '_') c = ' ';
    if (!sub.empty()) {
        const int sw = font.textWidth(sub, 1);
        font.draw(ren, (float(kWidth) - float(sw)) / 2.0f,
                  titleY + float(titleScale * 8) + 10.0f, 1, sub,
                  SDL_Color{180, 180, 180, 255});
    }

    // Пункты: выбранный инвертирован (жёлтый фон, чёрный текст).
    const MenuMetrics mm = menuMetrics(font, items, retroWindow);
    const std::vector<SDL_FRect> rects = menuRectsW(items.size(), mm.rowW);
    if (retroWindow && !rects.empty()) {
        const float padX = 24.0f;
        const float padY = 18.0f;
        const float winX = rects.front().x - padX;
        const float winY = rects.front().y - padY;
        const float winW = mm.rowW + padX * 2.0f;
        const float winH =
            (rects.back().y + rects.back().h - rects.front().y) + padY * 2.0f;

        const SDL_FRect shadow{winX + 10.0f, winY + 10.0f, winW, winH};
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 240);
        SDL_RenderFillRect(ren, &shadow);

        const SDL_FRect box{winX, winY, winW, winH};
        SDL_SetRenderDrawColor(ren, 0, 0, 150, 250);
        SDL_RenderFillRect(ren, &box);

        SDL_SetRenderDrawColor(ren, 235, 235, 245, 255);
        SDL_RenderRect(ren, &box);
        const SDL_FRect inner{winX + 3.0f, winY + 3.0f, winW - 6.0f,
                              winH - 6.0f};
        SDL_RenderRect(ren, &inner);

        const std::string credit = "By Copper Feet";
        const int cw = font.textWidth(credit, 2);
        font.draw(ren, float(kWidth) - float(cw) - 22.0f + 2.0f,
                  float(kHeight) - 34.0f + 2.0f, 2, credit,
                  SDL_Color{0, 0, 0, 255});
        font.draw(ren, float(kWidth) - float(cw) - 22.0f,
                  float(kHeight) - 34.0f, 2, credit,
                  SDL_Color{255, 220, 60, 255});
    }

    const int itemScale = mm.itemScale;
    const float itemH = float(br::FontAtlas::textHeight(itemScale));
    // Подпись не должна вылезать за плашку: чёрный текст на чёрном фоне
    // у выбранного пункта был бы невидим.
    auto fitted = [&](const std::string& prefix, const std::string& label) {
        const float avail = mm.rowW - 28.0f -
                            float(font.textWidth(prefix, itemScale));
        if (float(font.textWidth(label, itemScale)) <= avail)
            return prefix + label;
        return prefix +
               font.fitText(label, std::max(8.0f, avail), itemScale);
    };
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
                : (sel ? SDL_Color{0, 0, 0, 255}
                       : SDL_Color{230, 230, 230, 255});
        const float textY = row.y + (kRowH - itemH) / 2.0f;
        if (retroWindow) {
            const std::string line =
                fitted(std::to_string(i + 1) + " ", items[i].label);
            font.draw(ren, row.x + 14.0f, textY, itemScale, line, color);
        } else {
            const std::string label = fitted("", items[i].label);
            const int lw = font.textWidth(label, itemScale);
            font.draw(ren, row.x + (mm.rowW - float(lw)) / 2.0f,
                      textY, itemScale, label, color);
        }
        if (items[i].deletable)
            drawDeleteCross(ren, menuDeleteRect(row), items[i].enabled);
    }
    return rects;
}

int runMenu(SDL_Renderer* ren, br::FontAtlas& font, const std::string& title,
            const std::string& subtitle, const std::vector<MenuItem>& items,
            bool allowEsc,
            const std::function<void()>& renderBackground,
            int* deleteRequest) {
    if (items.empty()) return -1;
    // Ширина строк — как в drawMenu: клик и наведение должны попадать в
    // фактическую плашку пункта, а не в старую фиксированную ширину.
    const MenuMetrics mm = menuMetrics(font, items, false);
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
                if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) {
                    const int numIdx = int(sc - SDL_SCANCODE_1);
                    if (numIdx < n && items[std::size_t(numIdx)].enabled) {
                        sel = numIdx;
                        return sel;
                    }
                }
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
                } else if (sc == SDL_SCANCODE_DELETE && deleteRequest &&
                           items[std::size_t(sel)].enabled &&
                           items[std::size_t(sel)].deletable) {
                    *deleteRequest = sel;
                    return -2;
                } else if (sc == SDL_SCANCODE_ESCAPE && allowEsc) {
                    return -1;
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                const std::vector<SDL_FRect> rs =
                    menuRectsW(items.size(), mm.rowW);
                for (std::size_t i = 0; i < rs.size(); ++i)
                    if (items[i].enabled &&
                        inside(rs[i], ev.motion.x, ev.motion.y))
                        sel = int(i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                const std::vector<SDL_FRect> rs =
                    menuRectsW(items.size(), mm.rowW);
                for (std::size_t i = 0; i < rs.size(); ++i) {
                    if (items[i].deletable && items[i].enabled &&
                        inside(menuDeleteRect(rs[i]), ev.button.x,
                               ev.button.y)) {
                        if (deleteRequest) {
                            *deleteRequest = int(i);
                            return -2;
                        }
                    }
                    if (items[i].enabled &&
                        inside(rs[i], ev.button.x, ev.button.y)) {
                        std::printf("меню: клик по пункту %zu\n", i);
                        return int(i);
                    }
                }
            }
        }

        if (renderBackground) {
            renderBackground();
            drawMenu(ren, font, title, subtitle, items, sel, true, false);
        } else {
            drawMenu(ren, font, title, subtitle, items, sel, false, false);
        }
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return -1;
}

PauseResult PauseMenu::handleEvent(const SDL_Event& ev) {
    if (!visible_) return PauseResult::None;

    if (confirmRestart_) {
        const std::vector<SDL_FRect> rs =
            rects_.empty() ? menuRects(2) : rects_;
        if (ev.type == SDL_EVENT_KEY_DOWN) {
            const SDL_Scancode sc = ev.key.scancode;
            if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W ||
                sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                sel_ = 1 - sel_;
            } else if (sc == SDL_SCANCODE_ESCAPE) {
                confirmRestart_ = false;
                sel_ = 1;
                rects_.clear();
            } else if (sc == SDL_SCANCODE_RETURN ||
                       sc == SDL_SCANCODE_KP_ENTER ||
                       sc == SDL_SCANCODE_SPACE) {
                if (sel_ == 0) return PauseResult::Restart;
                confirmRestart_ = false;
                sel_ = 1;
                rects_.clear();
            }
        } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
            for (std::size_t i = 0; i < rs.size(); ++i)
                if (inside(rs[i], ev.motion.x, ev.motion.y)) sel_ = int(i);
        } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                   ev.button.button == SDL_BUTTON_LEFT) {
            for (std::size_t i = 0; i < rs.size(); ++i) {
                if (!inside(rs[i], ev.button.x, ev.button.y)) continue;
                if (i == 0) return PauseResult::Restart;
                confirmRestart_ = false;
                sel_ = 1;
                rects_.clear();
                break;
            }
        }
        return PauseResult::None;
    }

    const int n = 10;
    const std::vector<SDL_FRect> rs = rects_.empty() ? menuRects(n) : rects_;
    auto enabledAt = [&](int idx) { return idx != 3 || canLoad_; };
    auto resultAt = [&](int idx) {
        switch (idx) {
            case 0: return PauseResult::Resume;
            case 1: return PauseResult::Restart;
            case 2: return PauseResult::SaveGame;
            case 3: return PauseResult::LoadGame;
            case 4: return PauseResult::Briefing;
            case 5: return PauseResult::Music;
            case 6: return PauseResult::Settings;
            case 7: return PauseResult::PeasantSettings;
            case 8: return PauseResult::MainMenu;
            default: return PauseResult::Quit;
        }
    };
    auto triggerAt = [&](int idx) -> PauseResult {
        if (idx == 1) {
            confirmRestart_ = true;
            sel_ = 1;  // по умолчанию выбран «Нет»
            rects_.clear();
            return PauseResult::None;
        }
        return resultAt(idx);
    };

    if (ev.type == SDL_EVENT_KEY_DOWN) {
        const SDL_Scancode sc = ev.key.scancode;
        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
            for (int step = 1; step <= n; ++step) {
                const int cand = (sel_ + n - step) % n;
                if (enabledAt(cand)) {
                    sel_ = cand;
                    break;
                }
            }
        } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
            for (int step = 1; step <= n; ++step) {
                const int cand = (sel_ + step) % n;
                if (enabledAt(cand)) {
                    sel_ = cand;
                    break;
                }
            }
        } else if (sc == SDL_SCANCODE_ESCAPE) {
            return PauseResult::Resume;
        } else if (sc == SDL_SCANCODE_RETURN ||
                   sc == SDL_SCANCODE_KP_ENTER ||
                   sc == SDL_SCANCODE_SPACE) {
            if (enabledAt(sel_)) return triggerAt(sel_);
        }
    } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
        for (std::size_t i = 0; i < rs.size(); ++i)
            if (enabledAt(int(i)) &&
                inside(rs[i], ev.motion.x, ev.motion.y))
                sel_ = int(i);
    } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
               ev.button.button == SDL_BUTTON_LEFT) {
        for (std::size_t i = 0; i < rs.size(); ++i) {
            if (!enabledAt(int(i))) continue;
            if (!inside(rs[i], ev.button.x, ev.button.y)) continue;
            sel_ = int(i);
            return triggerAt(sel_);
        }
    }
    return PauseResult::None;
}

void PauseMenu::draw(SDL_Renderer* ren, br::FontAtlas& font,
                     const std::string& mission) {
    if (!visible_) return;
    if (confirmRestart_) {
        const std::vector<MenuItem> items = {{"Да, начать заново"}, {"Нет"}};
        rects_ = drawMenu(ren, font, "НАЧАТЬ С НАЧАЛА?",
                          "Текущий прогресс миссии будет потерян",
                          items, sel_, true);
        return;
    }
    std::vector<MenuItem> items;
    for (int i = 0; i < 10; ++i)
        items.push_back(MenuItem{kPauseLabels[i], i != 3 || canLoad_});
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
