// ui/intro — реализация оригинального вступления.
#include "ui/intro.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/file_io.h"
#include "game/camera.h"

namespace br {

namespace {

// Таблица кодов WFONT (WFLICTXT.DAT).
const char* const kWFontGlyphs[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", " ", "_",
    "А", "Б", "В", "Г", "Д", "Е", "Ж", "З", "И", "Й", "К", "Л", "М", "Н",
    "О", "П", "Р", "С", "Т", "У", "Ф", "Х", "Ц", "Ч", "Ш", "Щ", "Ъ", "Ы",
    "Ь", "Э", "Ю", "Я", ":", "?", ".", ",", "!",
    "а", "б", "в", "г", "д", "е", "ж", "з", "и", "й", "к", "л", "м", "н",
    "о", "п", "р", "с", "т", "у", "ф", "х", "ц", "ч", "ш", "щ",
    "ь", "ы", "ъ", "э", "ю", "я", "ё",
    "N", "R", "S", "I", "F", "Y", "(", ")", "%", "/", "-",
    "^", "^", "^", "^", "^", "*", "'", "a", "b", "c", "D", "d", "e", "f",
    "g", "h", "<", ">", "G", "J", "L", "U"};
constexpr int kWFontGlyphCount =
    int(sizeof(kWFontGlyphs) / sizeof(kWFontGlyphs[0]));

const char* const kSceneNames[18] = {
    "WANI2", "WANI3", "WANI4", "WANI5", "WANI6", "WANI7",
    "WANI8", "WANI9", "WANIA", "WANIB", "WANIC", "WANID",
    "WANIE", "WANIF", "WANIG", "WANIH", "WANII", "WANIJ"};

constexpr std::uint8_t kSceneColors[18] = {
    0x78, 0x7A, 0x60, 0x69, 0x38, 0x68, 0x71, 0x78, 0x70,
    0x68, 0x79, 0x30, 0x70, 0x72, 0x78, 0x68, 0x68, 0x68};

constexpr int kSceneDelay[18] = {
    4, 3, 3, 3, 3, 2, 3, 4, 3, 3, 3, 4, 3, 3, 2, 4, 4, 4};

constexpr int kPl5Table[32] = {
    0, 3, 0, 6, 6, 0, 3, 0, 0, 0, 0, 6, 0, 3, 0, 0,
    6, 0, 0, 0, 3, 3, 0, 3, 0, 3, 0, 6, 0, 0, 6, 0};

SDL_Color zxColor(int idx, bool bright) {
    const std::uint8_t v = bright ? 255 : 205;
    switch (idx & 7) {
        case 0: return {0, 0, 0, 255};
        case 1: return {0, 0, v, 255};
        case 2: return {v, 0, 0, 255};
        case 3: return {v, 0, v, 255};
        case 4: return {0, v, 0, 255};
        case 5: return {0, v, v, 255};
        case 6: return {v, v, 0, 255};
        default: return {v, v, v, 255};
    }
}

std::vector<std::array<std::string, 16>> loadIntroSlides() {
    std::vector<std::array<std::string, 16>> slides(36);
    std::FILE* f = openFileUtf8("assets/intro/WFLICTXT.DAT", "rb");
    if (!f) return slides;

    std::vector<std::uint8_t> raw(7488, 10);
    std::fread(raw.data(), 1, raw.size(), f);
    std::fclose(f);

    for (int s = 0; s < 36; ++s) {
        for (int row = 0; row < 16; ++row) {
            std::string line;
            for (int col = 0; col < 13; ++col) {
                const std::uint8_t code =
                    raw[std::size_t(s * 208 + row * 13 + col)];
                line += (code < kWFontGlyphCount) ? kWFontGlyphs[code] : " ";
            }
            while (!line.empty() && line.back() == ' ') line.pop_back();
            slides[std::size_t(s)][std::size_t(row)] = line;
        }
    }
    return slides;
}

std::array<SDL_Texture*, 16> loadSceneTextures(SDL_Renderer* ren,
                                               const char* sceneName) {
    std::array<SDL_Texture*, 16> frames{};
    for (int f = 0; f < 16; ++f) {
        const int part = f / 8;
        const int idx = f % 8;
        char buf[256];
        std::snprintf(buf, sizeof(buf), "assets/intro/%s_%d_f%d_x2.png",
                      sceneName, part, idx);
        SDL_Surface* surf = SDL_LoadPNG(buf);
        if (!surf) {
            std::snprintf(buf, sizeof(buf), "assets/intro/%s_%d_f%d.png",
                          sceneName, part, idx);
            surf = SDL_LoadPNG(buf);
        }
        if (!surf) continue;
        SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, surf);
        SDL_DestroySurface(surf);
        if (tex) {
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
            frames[std::size_t(f)] = tex;
        }
    }
    return frames;
}

std::vector<std::string> loadFinaleLines(bool isKung) {
    std::vector<std::string> lines;
    const char* path = isKung ? "assets/intro/WVICTORC.DAT"
                              : "assets/intro/WVICTHUM.DAT";
    std::FILE* f = openFileUtf8(path, "rb");
    if (!f) return lines;

    std::vector<std::uint8_t> raw;
    std::uint8_t chunk[1024];
    std::size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        raw.insert(raw.end(), chunk, chunk + n);
    std::fclose(f);
    for (std::size_t off = 0; off + 12 <= raw.size(); off += 12) {
        if (raw[off] >= 126) break;
        std::string line;
        for (int c = 0; c < 12; ++c) {
            const std::uint8_t code = raw[off + std::size_t(c)];
            if (code >= 126) break;
            line += (code < kWFontGlyphCount) ? kWFontGlyphs[code] : " ";
        }
        while (!line.empty() && line.back() == ' ') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

void destroySceneTextures(std::array<SDL_Texture*, 16>& frames) {
    for (SDL_Texture*& tex : frames) {
        if (tex) SDL_DestroyTexture(tex);
        tex = nullptr;
    }
}

enum class PlayMode {
    Forward,
    PingPongFB,
    PingPongBF,
    Catapult,
    Finale
};

struct SceneStep {
    int sceneIdx;
    PlayMode mode;
    int cycles;
    int firstTextTicks;
};

}  // namespace

void runIntro(SDL_Renderer* ren, br::FontAtlas& font, br::MusicPlayer& music,
              bool musicEnabled) {
    if (!ren) return;

    const std::string prevTrack = music.currentTrack();
    if (musicEnabled) {
        const char* tracks[] = {"assets/music/forgivme.wav",
                                "assets/music/FORGIVME.wav"};
        for (const char* p : tracks)
            if (music.playWav(p, true)) break;
    }

    const auto slides = loadIntroSlides();
    const SceneStep steps[] = {
        {0, PlayMode::PingPongFB, 12, 800},
        {1, PlayMode::Forward, 21, 450},
        {2, PlayMode::Forward, 35, 800},
        {3, PlayMode::Forward, 43, 800},
        {4, PlayMode::Forward, 42, 800},
        {5, PlayMode::PingPongFB, 26, 800},
        {6, PlayMode::PingPongBF, 20, 800},
        {7, PlayMode::Forward, 34, 800},
        {8, PlayMode::PingPongFB, 17, 800},
        {9, PlayMode::Forward, 26, 800},
        {10, PlayMode::Forward, 28, 800},
        {11, PlayMode::Forward, 25, 800},
        {12, PlayMode::Forward, 32, 800},
        {13, PlayMode::Catapult, 1, 800},
        {14, PlayMode::Forward, 84, 800},
        {15, PlayMode::Forward, 23, 800},
        {16, PlayMode::Finale, 1, 800}};

    struct FrameTick {
        int frame;
        int delay;
        bool altScene;
    };

    bool quitAll = false;
    for (const SceneStep& st : steps) {
        if (quitAll) break;

        auto texA = loadSceneTextures(ren, kSceneNames[st.sceneIdx]);
        std::array<SDL_Texture*, 16> texB{};
        if (st.mode == PlayMode::Finale)
            texB = loadSceneTextures(ren, kSceneNames[17]);

        std::vector<FrameTick> seq;
        const int baseDelay = kSceneDelay[st.sceneIdx];
        if (st.mode == PlayMode::Forward) {
            for (int c = 0; c < st.cycles; ++c)
                for (int f = 0; f < 16; ++f)
                    seq.push_back({f, baseDelay, false});
        } else if (st.mode == PlayMode::PingPongFB) {
            for (int c = 0; c < st.cycles; ++c) {
                for (int f = 0; f < 16; ++f)
                    seq.push_back({f, baseDelay, false});
                for (int f = 15; f >= 0; --f)
                    seq.push_back({f, baseDelay, false});
            }
        } else if (st.mode == PlayMode::PingPongBF) {
            for (int c = 0; c < st.cycles; ++c) {
                for (int f = 15; f >= 0; --f)
                    seq.push_back({f, baseDelay, false});
                for (int f = 0; f < 16; ++f)
                    seq.push_back({f, baseDelay, false});
            }
        } else if (st.mode == PlayMode::Catapult) {
            for (int c = 0; c < 84; ++c)
                for (int f = 0; f < 4; ++f)
                    seq.push_back({f, baseDelay, false});
            for (int f = 4; f < 8; ++f)
                seq.push_back({f, baseDelay, false});
            for (int f = 8; f < 12; ++f)
                seq.push_back({f, baseDelay, false});
            for (int c = 0; c < 44; ++c)
                for (int f = 0; f < 16; ++f)
                    seq.push_back({f, baseDelay, false});
        } else {
            const struct { int cycles; int delay; } phases[4] = {
                {14, 4}, {16, 3}, {18, 2}, {32, 1}};
            int pCnt = 0;
            for (const auto& ph : phases) {
                for (int c = 0; c < ph.cycles; ++c) {
                    pCnt = (pCnt + 1) & 31;
                    const bool alt = (kPl5Table[pCnt] != 0);
                    for (int f = 0; f < 16; ++f)
                        seq.push_back({f, ph.delay, alt});
                }
            }
        }

        const std::uint8_t attr = kSceneColors[st.sceneIdx];
        const bool bright = (attr & 0x40) != 0;
        const SDL_Color paperCol = zxColor((attr >> 3) & 7, bright);
        const SDL_Color inkCol = zxColor(attr & 7, bright);

        std::size_t seqIdx = 0;
        int tickInFrame = 0;
        int totalTicks = 0;
        bool nextScene = false;
        Uint64 lastMs = SDL_GetTicks();
        double accumMs = 0.0;

        while (!nextScene && !quitAll && seqIdx < seq.size()) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                if (ev.type == SDL_EVENT_QUIT) {
                    quitAll = true;
                } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                    const SDL_Scancode sc = ev.key.scancode;
                    if (sc == SDL_SCANCODE_ESCAPE) {
                        quitAll = true;
                    } else if (sc == SDL_SCANCODE_SPACE ||
                               sc == SDL_SCANCODE_RETURN ||
                               sc == SDL_SCANCODE_KP_ENTER ||
                               sc == SDL_SCANCODE_RIGHT) {
                        nextScene = true;
                    }
                } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    if (ev.button.button == SDL_BUTTON_RIGHT)
                        quitAll = true;
                    else if (ev.button.button == SDL_BUTTON_LEFT)
                        nextScene = true;
                }
            }

            const Uint64 nowMs = SDL_GetTicks();
            accumMs += std::min(double(nowMs - lastMs), 200.0);
            lastMs = nowMs;
            while (accumMs >= 20.0 && seqIdx < seq.size()) {
                accumMs -= 20.0;
                ++totalTicks;
                ++tickInFrame;
                if (tickInFrame >= seq[seqIdx].delay) {
                    tickInFrame = 0;
                    ++seqIdx;
                }
            }
            if (seqIdx >= seq.size()) break;

            SDL_SetRenderDrawColor(ren, 12, 16, 28, 255);
            SDL_RenderClear(ren);

            const float scale = std::min(float(kWidth) / 256.0f,
                                         float(kHeight) / 192.0f);
            const float scrW = 256.0f * scale;
            const float scrH = 192.0f * scale;
            const float ox = (float(kWidth) - scrW) * 0.5f;
            const float oy = (float(kHeight) - scrH) * 0.5f;

            const SDL_FRect frameRect{ox, oy, scrW, scrH};
            SDL_SetRenderDrawColor(ren, 28, 42, 72, 255);
            SDL_RenderFillRect(ren, &frameRect);
            SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
            SDL_RenderRect(ren, &frameRect);

            const std::string hdr = "ЧЁРНЫЙ ВОРОН";
            const int hdrW = font.textWidth(hdr, 2);
            font.draw(ren, ox + (scrW - float(hdrW)) * 0.5f,
                      oy + 10.0f * scale, 2, hdr,
                      SDL_Color{255, 220, 60, 255});

            const SDL_FRect animRect{ox + 8.0f * scale,
                                     oy + 40.0f * scale,
                                     112.0f * scale, 144.0f * scale};
            SDL_SetRenderDrawColor(ren, paperCol.r, paperCol.g, paperCol.b,
                                   255);
            SDL_RenderFillRect(ren, &animRect);
            const FrameTick cur = seq[seqIdx];
            SDL_Texture* tex = cur.altScene
                                   ? texB[std::size_t(cur.frame)]
                                   : texA[std::size_t(cur.frame)];
            if (tex) {
                SDL_SetTextureColorMod(tex, inkCol.r, inkCol.g, inkCol.b);
                SDL_RenderTexture(ren, tex, nullptr, &animRect);
            }
            SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
            SDL_RenderRect(ren, &animRect);

            const SDL_FRect textRect{ox + 128.0f * scale,
                                     oy + 40.0f * scale,
                                     120.0f * scale, 144.0f * scale};
            SDL_SetRenderDrawColor(ren, 10, 14, 36, 255);
            SDL_RenderFillRect(ren, &textRect);
            SDL_SetRenderDrawColor(ren, 140, 160, 210, 255);
            SDL_RenderRect(ren, &textRect);

            const int secondHalf =
                (totalTicks >= st.firstTextTicks) ? 1 : 0;
            const int slideIdx =
                std::min(35, st.sceneIdx * 2 + secondHalf);
            const auto& lines = slides[std::size_t(slideIdx)];
            const int textScale = (scale >= 3.5f) ? 2 : 1;
            const float lineStep = textRect.h / 16.5f;
            for (int r = 0; r < 16; ++r) {
                const std::string& ln = lines[std::size_t(r)];
                if (ln.empty()) continue;
                const int lw = font.textWidth(ln, textScale);
                const float lx = textRect.x +
                                 (textRect.w - float(lw)) * 0.5f;
                const float ly = textRect.y + 6.0f + float(r) * lineStep;
                font.draw(ren, lx, ly, textScale, ln,
                          SDL_Color{235, 240, 255, 255});
            }

            const std::string hint =
                "Space / ЛКМ — далее   Esc / ПКМ — в меню";
            const int hintW = font.textWidth(hint, 1);
            font.draw(ren, (float(kWidth) - float(hintW)) * 0.5f,
                      float(kHeight) - 16.0f, 1, hint,
                      SDL_Color{160, 165, 180, 255});
            SDL_RenderPresent(ren);
            SDL_Delay(16);
        }

        destroySceneTextures(texA);
        destroySceneTextures(texB);
    }

    if (musicEnabled && !prevTrack.empty())
        music.playWav("assets/music/" + prevTrack, true);
    else if (!musicEnabled)
        music.stop();
}

void runFinale(SDL_Renderer* ren, br::FontAtlas& font, br::MusicPlayer& music,
               bool musicEnabled, bool isKung) {
    if (!ren) return;

    const std::string prevTrack = music.currentTrack();
    if (musicEnabled) {
        const char* tracks[2] = {
            isKung ? "assets/music/crow_k.wav" : "assets/music/crow_h.wav",
            isKung ? "assets/music/CROW_K.wav" : "assets/music/CROW_H.wav"};
        for (const char* p : tracks)
            if (music.playWav(p, true)) break;
    }

    const auto lines = loadFinaleLines(isKung);
    std::array<SDL_Texture*, 16> tex[3] = {
        loadSceneTextures(ren, isKung ? "WANIX" : "WANIU"),
        loadSceneTextures(ren, isKung ? "WANIY" : "WANIV"),
        loadSceneTextures(ren, isKung ? "WANIZ" : "WANIW")};

    struct FinFrame {
        int scene;
        int frame;
    };
    std::vector<FinFrame> queue;
    auto refillQueue = [&]() {
        if (isKung) {
            for (int s = 0; s < 3; ++s)
                for (int f = 0; f < 16; ++f) queue.push_back({s, f});
        } else if ((std::rand() % 256) >= 90) {
            for (int f = 0; f < 16; ++f) queue.push_back({0, f});
            for (int f = 0; f < 8; ++f) queue.push_back({1, f});
        } else {
            for (int f = 8; f < 16; ++f) queue.push_back({1, f});
            for (int f = 0; f < 16; ++f) queue.push_back({2, f});
        }
    };

    const int introWaitTicks = isKung ? 450 : 1400;
    const int frameDelay = isKung ? 3 : 5;
    const SDL_Color paperCol = isKung ? zxColor(5, true) : zxColor(6, true);
    const SDL_Color inkCol = zxColor(0, true);

    int totalTicks = 0;
    int tickInFrame = 0;
    std::size_t qIdx = 0;
    bool running = true;
    Uint64 lastMs = SDL_GetTicks();
    double accumMs = 0.0;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT ||
                ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                running = false;
            } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE ||
                    sc == SDL_SCANCODE_SPACE ||
                    sc == SDL_SCANCODE_RETURN ||
                    sc == SDL_SCANCODE_KP_ENTER)
                    running = false;
            }
        }

        const Uint64 nowMs = SDL_GetTicks();
        accumMs += std::min(double(nowMs - lastMs), 200.0);
        lastMs = nowMs;
        while (accumMs >= 20.0) {
            accumMs -= 20.0;
            ++totalTicks;
            if (totalTicks > introWaitTicks) {
                if (qIdx >= queue.size()) {
                    queue.clear();
                    qIdx = 0;
                    refillQueue();
                }
                ++tickInFrame;
                if (tickInFrame >= frameDelay) {
                    tickInFrame = 0;
                    ++qIdx;
                }
            }
        }

        SDL_SetRenderDrawColor(ren, 10, 12, 22, 255);
        SDL_RenderClear(ren);
        const float scale = std::min(float(kWidth) / 256.0f,
                                     float(kHeight) / 192.0f);
        const float scrW = 256.0f * scale;
        const float scrH = 192.0f * scale;
        const float ox = (float(kWidth) - scrW) * 0.5f;
        const float oy = (float(kHeight) - scrH) * 0.5f;
        const SDL_FRect frameRect{ox, oy, scrW, scrH};
        SDL_SetRenderDrawColor(ren, 26, 36, 62, 255);
        SDL_RenderFillRect(ren, &frameRect);
        SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
        SDL_RenderRect(ren, &frameRect);

        const std::string hdr =
            isKung ? "ПОБЕДА КУНГОВ!" : "ПОБЕДА ЛЮДЕЙ!";
        const int hdrW = font.textWidth(hdr, 2);
        font.draw(ren, ox + (scrW - float(hdrW)) * 0.5f,
                  oy + 10.0f * scale, 2, hdr,
                  SDL_Color{255, 220, 60, 255});

        const SDL_FRect animRect{ox + 8.0f * scale, oy + 40.0f * scale,
                                 112.0f * scale, 144.0f * scale};
        SDL_SetRenderDrawColor(ren, paperCol.r, paperCol.g, paperCol.b, 255);
        SDL_RenderFillRect(ren, &animRect);
        if (totalTicks > introWaitTicks && !queue.empty()) {
            const FinFrame cur = queue[std::min(qIdx, queue.size() - 1)];
            SDL_Texture* t = tex[cur.scene][std::size_t(cur.frame)];
            if (t) {
                SDL_SetTextureColorMod(t, inkCol.r, inkCol.g, inkCol.b);
                SDL_RenderTexture(ren, t, nullptr, &animRect);
            }
        }
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        SDL_RenderRect(ren, &animRect);

        const SDL_FRect textRect{ox + 132.0f * scale, oy + 40.0f * scale,
                                 116.0f * scale, 144.0f * scale};
        SDL_SetRenderDrawColor(ren, 12, 16, 36, 255);
        SDL_RenderFillRect(ren, &textRect);
        SDL_SetRenderDrawColor(ren, 140, 160, 210, 255);
        SDL_RenderRect(ren, &textRect);

        if (!lines.empty()) {
            const int textScale = (scale >= 3.5f) ? 2 : 1;
            const float lineH =
                float(br::FontAtlas::textHeight(textScale)) + 6.0f;
            const float scrollPx = (float(totalTicks) / 28.0f) * lineH;
            const float totalH =
                float(lines.size()) * lineH + textRect.h;
            const float offset = std::fmod(scrollPx, totalH);
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const float y = textRect.y + textRect.h - offset +
                                float(i) * lineH;
                if (y + lineH < textRect.y ||
                    y > textRect.y + textRect.h - 8.0f)
                    continue;
                const int lw = font.textWidth(lines[i], textScale);
                const float lx =
                    textRect.x + (textRect.w - float(lw)) * 0.5f;
                font.draw(ren, lx, y, textScale, lines[i],
                          SDL_Color{240, 242, 255, 255});
            }
        }

        const std::string hint = "Space / Esc / ЛКМ — закрыть";
        const int hintW = font.textWidth(hint, 1);
        font.draw(ren, (float(kWidth) - float(hintW)) * 0.5f,
                  float(kHeight) - 16.0f, 1, hint,
                  SDL_Color{160, 165, 180, 255});
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }

    for (int i = 0; i < 3; ++i) destroySceneTextures(tex[i]);

    if (musicEnabled && !prevTrack.empty())
        music.playWav("assets/music/" + prevTrack, true);
    else if (!musicEnabled)
        music.stop();
}

}  // namespace br
