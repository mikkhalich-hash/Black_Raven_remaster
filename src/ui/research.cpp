// ui/research — экран исследований: реализация.
//
// Подробное описание — в ui/research.h.
#include "ui/ui_config.h"
#include "ui/research.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/sim.h"
#include "core/tech.h"

namespace br {

namespace {

float researchRowWidth() {
    return std::min(660.0f, float(kWidth) - 24.0f);
}
constexpr float kRowH = 28.0f;
constexpr float kRowGap = 5.0f;

bool inside(const SDL_FRect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

// Сколько уровней в ветке.
int maxLevel(const TechTree& tree, std::size_t branch) {
    if (branch >= tree.research.size()) return 0;
    return int(tree.research[branch].levels.size());
}

}  // namespace

std::vector<SDL_FRect> researchRowRects() {
    std::vector<SDL_FRect> rows;
    const std::size_t n = 7;   // веток в tech.json
    const float rowW = researchRowWidth();
    float y = float(kHeight) * 0.24f;
    const float x0 = (float(kWidth) - rowW) / 2.0f;
    for (std::size_t i = 0; i < n; ++i) {
        rows.push_back(SDL_FRect{x0, y, rowW, kRowH});
        y += kRowH + kRowGap;
    }
    return rows;
}

SDL_FRect researchStudyRect() {
    return SDL_FRect{float(kWidth) / 2.0f - 180.0f, float(kHeight) * 0.76f,
                     160.0f, 32.0f};
}

SDL_FRect researchCloseRect() {
    return SDL_FRect{float(kWidth) / 2.0f + 20.0f, float(kHeight) * 0.76f,
                     160.0f, 32.0f};
}

void drawResearch(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
                  const br::Content& content, int side, int sel) {
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);

    const int titleScale = 2;
    const std::string title = "ИССЛЕДОВАНИЯ";
    const int tw = font.textWidth(title, titleScale);
    font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, kHeight * 0.10f,
              titleScale, title, SDL_Color{255, 220, 60, 255});

    const std::vector<SDL_FRect> rows = researchRowRects();
    const TechTree& tree = content.tech;
    for (std::size_t i = 0; i < rows.size() && i < tree.research.size(); ++i) {
        const Research& r = tree.research[i];
        const SDL_FRect& row = rows[i];
        const bool cur = int(i) == sel;
        if (cur) {
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderFillRect(ren, &row);
        }
        const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                : SDL_Color{230, 230, 230, 255};

        const float colLvl = row.x + row.w * 0.44f;
        const float colCost = row.x + row.w * 0.59f;
        const float colTime = row.x + row.w * 0.79f;
        const std::string fitName = font.fitText(
            r.name, colLvl - (row.x + 8.0f) - 8.0f, 1, 4);
        font.draw(ren, row.x + 8.0f, row.y + 10.0f, 1, fitName, c);

        const int level = researchLevel(sim, side, int(i));
        const int maxL = maxLevel(tree, i);
        const std::string lvl =
            "ур. " + std::to_string(level) + "/" + std::to_string(maxL);
        font.draw(ren, colLvl, row.y + 10.0f, 1, lvl, c);

        // Ход исследования: идёт — осталось тиков, иначе цена/время.
        const int rIdx = (side >= 0 && side <= 1) ? (side * 7 + int(i)) : -1;
        const int ticks = (rIdx >= 0 &&
                           std::size_t(rIdx) < sim.researchTicks.size())
                              ? sim.researchTicks[std::size_t(rIdx)]
                              : 0;
        std::string costText;
        std::string timeText;
        if (level >= maxL) {
            costText = "максимум";
        } else {
            const TechStep step = techLevelFor(tree, r.id, level + 1);
            costText = "цена " + std::to_string(step.cost);
            timeText = "время " + std::to_string(step.time);
        }
        if (ticks > 0) {
            costText = "идёт";
            timeText = "осталось " + std::to_string(ticks);
        }
        font.draw(ren, colCost, row.y + 10.0f, 1, costText, c);
        font.draw(ren, colTime, row.y + 10.0f, 1, timeText, c);
    }

    // Кнопки.
    const SDL_FRect study = researchStudyRect();
    const SDL_FRect close = researchCloseRect();
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &study);
    SDL_RenderRect(ren, &close);
    const std::string s1 = "Изучить";
    const std::string s2 = "Закрыть";
    font.draw(ren, study.x + (study.w - float(font.textWidth(s1, 1))) / 2.0f,
              study.y + 12.0f, 1, s1, SDL_Color{255, 220, 60, 255});
    font.draw(ren, close.x + (close.w - float(font.textWidth(s2, 1))) / 2.0f,
              close.y + 12.0f, 1, s2, SDL_Color{255, 220, 60, 255});

    font.draw(ren, float(kWidth) / 2.0f - 230.0f, float(kHeight) * 0.84f, 1,
              "стрелки: выбор, пробел: изучить, кнопка: закрыть",
              SDL_Color{150, 150, 150, 255});
}

bool runResearch(SDL_Renderer* ren, br::FontAtlas& font, br::SimState& sim,
                 const br::Content& content, int side) {
    int sel = 0;
    bool started = false;
    bool running = true;

    while (running) {
        const std::vector<SDL_FRect> rows = researchRowRects();
        const SDL_FRect study = researchStudyRect();
        const SDL_FRect close = researchCloseRect();

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return started;
            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i], ev.motion.x, ev.motion.y)) sel = int(i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(close, ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                if (inside(study, ev.button.x, ev.button.y)) {
                    std::string why;
                    if (br::requestResearch(sim, content, side, sel, &why))
                        started = true;
                    else
                        std::printf("исследование: нельзя: %s\n", why.c_str());
                    continue;
                }
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i], ev.button.x, ev.button.y)) sel = int(i);
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                const int n = int(rows.size());
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_TAB) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + n - 1) % n;
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % n;
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    std::string why;
                    if (br::requestResearch(sim, content, side, sel, &why))
                        started = true;
                    else
                        std::printf("исследование: нельзя: %s\n", why.c_str());
                }
            }
        }

        drawResearch(ren, font, sim, content, side, sel);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return started;
}

}  // namespace br
