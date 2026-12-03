// ui/settings — настройки игры: реализация.
//
// Подробное описание — в ui/settings.h.
#include "ui/settings.h"

#include <cstdio>

#include "core/json.h"
#include "game/camera.h"

namespace br {

namespace {

constexpr const char* kRows[3] = {"Громкость музыки", "Громкость эффектов",
                                  "Скорость игры"};
constexpr int kRowCount = 3;
constexpr float kRowW = 460.0f;
constexpr float kRowH = 30.0f;
constexpr float kRowGap = 8.0f;
constexpr float kBtn = 24.0f;

// Значение строки для показа.
std::string rowValue(const GameSettings& s, int row) {
    if (row == 0) return std::to_string(s.musicVolume) + " %";
    if (row == 1) return std::to_string(s.soundVolume) + " %";
    return std::to_string(s.gameSpeed) + " %";
}

// Меняет значение строки на delta.
void changeValue(GameSettings& s, int row, int delta) {
    if (row == 0) {
        s.musicVolume = SDL_clamp(s.musicVolume + delta * 10, 0, 100);
    } else if (row == 1) {
        s.soundVolume = SDL_clamp(s.soundVolume + delta * 10, 0, 100);
    } else {
        // 50 → 100 → 200 → 50 ...
        if (delta > 0) s.gameSpeed = (s.gameSpeed == 50) ? 100 : 200;
        else s.gameSpeed = (s.gameSpeed == 200) ? 100 : 50;
    }
}

bool inside(const SDL_FRect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

}  // namespace

std::vector<SettingsRowRect> settingsLayout() {
    std::vector<SettingsRowRect> rows;
    float y = float(kHeight) * 0.32f;
    const float x0 = (float(kWidth) - kRowW) / 2.0f;
    for (int i = 0; i < kRowCount; ++i) {
        SettingsRowRect r;
        r.row = SDL_FRect{x0, y, kRowW, kRowH};
        r.minus = SDL_FRect{x0 + kRowW - 2.0f * kBtn - 8.0f, y + 3.0f, kBtn, kBtn};
        r.plus = SDL_FRect{x0 + kRowW - kBtn - 4.0f, y + 3.0f, kBtn, kBtn};
        rows.push_back(r);
        y += kRowH + kRowGap;
    }
    return rows;
}

SDL_FRect settingsDoneRect() {
    const float w = 160.0f;
    const float h = 30.0f;
    return SDL_FRect{(float(kWidth) - w) / 2.0f, float(kHeight) * 0.78f, w, h};
}

std::string loadSettings(const std::string& path, GameSettings& out) {
    json::Value root;
    std::string err;
    // Нет файла или ошибка — значения по умолчанию, без шума.
    if (!json::parseFile(path, root, err)) return {};
    if (!root.isObject()) return {};
    if (const json::Value* v = root.find("music_volume"))
        out.musicVolume = SDL_clamp(v->asInt(100), 0, 100);
    if (const json::Value* v = root.find("sound_volume"))
        out.soundVolume = SDL_clamp(v->asInt(100), 0, 100);
    if (const json::Value* v = root.find("game_speed")) {
        const int g = v->asInt(100);
        out.gameSpeed = (g == 50 || g == 200) ? g : 100;
    }
    return {};
}

bool saveSettings(const std::string& path, const GameSettings& settings) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const std::string text =
        "{\n \"version\": 1,\n \"music_volume\": " +
        std::to_string(settings.musicVolume) + ",\n \"sound_volume\": " +
        std::to_string(settings.soundVolume) + ",\n \"game_speed\": " +
        std::to_string(settings.gameSpeed) + "\n}\n";
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
    return true;
}

void applySettings(const GameSettings& settings, MusicPlayer* music,
                   SoundPlayer* sound) {
    if (music) music->setVolume(settings.musicVolume);
    if (sound) sound->setVolume(settings.soundVolume);
}

void drawSettings(SDL_Renderer* ren, br::FontAtlas& font,
                  const GameSettings& settings, int sel) {
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);

    const int titleScale = 2;
    const std::string title = "НАСТРОЙКИ";
    const int tw = font.textWidth(title, titleScale);
    font.draw(ren, (float(kWidth) - float(tw)) / 2.0f, kHeight * 0.15f,
              titleScale, title, SDL_Color{255, 220, 60, 255});

    const std::vector<SettingsRowRect> rows = settingsLayout();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const SettingsRowRect& r = rows[i];
        const bool cur = int(i) == sel;
        if (cur) {
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderFillRect(ren, &r.row);
        }
        const SDL_Color c = cur ? SDL_Color{0, 0, 0, 255}
                                : SDL_Color{230, 230, 230, 255};
        font.draw(ren, r.row.x + 10.0f, r.row.y + 11.0f, 1, kRows[i], c);

        // Значение перед кнопками, по правому краю.
        const std::string val = rowValue(settings, int(i));
        const int vw = font.textWidth(val, 1);
        font.draw(ren, r.minus.x - 12.0f - float(vw), r.row.y + 11.0f, 1, val,
                  c);

        // Кнопки «-» и «+»: символы рисуем линиями (в шрифте нет «+»).
        for (int b = 0; b < 2; ++b) {
            const SDL_FRect& br = (b == 0) ? r.minus : r.plus;
            SDL_SetRenderDrawColor(ren, cur ? 0 : 70, cur ? 0 : 70,
                                   cur ? 0 : 70, 255);
            SDL_RenderFillRect(ren, &br);
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderRect(ren, &br);
            const SDL_FRect hbar{br.x + 6.0f, br.y + kBtn / 2.0f - 1.5f,
                                 kBtn - 12.0f, 3.0f};
            SDL_RenderFillRect(ren, &hbar);
            if (b == 1) {
                const SDL_FRect vbar{br.x + kBtn / 2.0f - 1.5f, br.y + 6.0f,
                                     3.0f, kBtn - 12.0f};
                SDL_RenderFillRect(ren, &vbar);
            }
        }
    }

    // Кнопка «Готово».
    const SDL_FRect done = settingsDoneRect();
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &done);
    const std::string label = "Готово";
    const int lw = font.textWidth(label, 1);
    font.draw(ren, done.x + (done.w - float(lw)) / 2.0f, done.y + 11.0f, 1,
              label, SDL_Color{255, 220, 60, 255});

    font.draw(ren, float(kWidth) / 2.0f - 220.0f, float(kHeight) * 0.85f, 1,
              "стрелки: изменить, пробел: готово", SDL_Color{150, 150, 150, 255});
}

bool runSettings(SDL_Renderer* ren, br::FontAtlas& font, GameSettings& settings,
                 MusicPlayer* music, SoundPlayer* sound) {
    int sel = 0;
    bool changed = false;
    bool running = true;

    while (running) {
        const std::vector<SettingsRowRect> rows = settingsLayout();
        const SDL_FRect done = settingsDoneRect();

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) return changed;

            if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (std::size_t i = 0; i < rows.size(); ++i)
                    if (inside(rows[i].row, ev.motion.x, ev.motion.y))
                        sel = int(i);
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                if (inside(done, ev.button.x, ev.button.y)) {
                    running = false;
                    continue;
                }
                for (std::size_t i = 0; i < rows.size(); ++i) {
                    if (inside(rows[i].minus, ev.button.x, ev.button.y)) {
                        sel = int(i);
                        changeValue(settings, int(i), -1);
                        applySettings(settings, music, sound);
                        changed = true;
                    } else if (inside(rows[i].plus, ev.button.x, ev.button.y)) {
                        sel = int(i);
                        changeValue(settings, int(i), +1);
                        applySettings(settings, music, sound);
                        changed = true;
                    } else if (inside(rows[i].row, ev.button.x, ev.button.y)) {
                        sel = int(i);
                    }
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_BACKSPACE ||
                    sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
                    sc == SDL_SCANCODE_SPACE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + kRowCount - 1) % kRowCount;
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % kRowCount;
                } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
                    changeValue(settings, sel, -1);
                    applySettings(settings, music, sound);
                    changed = true;
                } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
                    changeValue(settings, sel, +1);
                    applySettings(settings, music, sound);
                    changed = true;
                }
            }
        }

        drawSettings(ren, font, settings, sel);
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

}  // namespace br
