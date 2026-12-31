// ui/intro — реализация оригинального вступления.
#include "ui/ui_config.h"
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

namespace br {

namespace {

// Таблица кодов WFONT больше не нужна: тексты читаются из UTF-8.

const char* const kSceneNames[18] = {
    "WANI2", "WANI3", "WANI4", "WANI5", "WANI6", "WANI7",
    "WANI8", "WANI9", "WANIA", "WANIB", "WANIC", "WANID",
    "WANIE", "WANIF", "WANIG", "WANIH", "WANII", "WANIJ"};

constexpr int kSceneDelay[18] = {
    4, 3, 3, 3, 3, 2, 3, 4, 3, 3, 3, 4, 3, 3, 2, 4, 4, 4};

constexpr int kPl5Table[32] = {
    0, 3, 0, 6, 6, 0, 3, 0, 0, 0, 0, 6, 0, 3, 0, 0,
    6, 0, 0, 0, 3, 3, 0, 3, 0, 3, 0, 6, 0, 0, 6, 0};

constexpr SDL_Color kPaperBlack{0, 0, 0, 255};
constexpr SDL_Color kPaperRed{205, 0, 0, 255};
constexpr SDL_Color kPaperGreen{0, 205, 0, 255};
constexpr SDL_Color kPaperBlue{0, 0, 205, 255};
constexpr SDL_Color kPaperCyan{0, 205, 205, 255};
constexpr SDL_Color kPaperYellow{205, 205, 0, 255};
constexpr SDL_Color kPaperDarkCyan{0, 120, 120, 255};

// Канонические ZX-атрибуты каналов интро (fCOLOR из W&INTRO.A80).
constexpr std::uint8_t kFlickColors[18] = {
    0x78, 0x7A, 0x60, 0x69, 0x38, 0x68, 0x71, 0x78, 0x70,
    0x68, 0x79, 0x30, 0x70, 0x72, 0x78, 0x68, 0x78, 0x78};

SDL_Color zxColor(int idx, bool bright) {    const Uint8 v = bright ? 255 : 205;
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

void decodeZxAttr(std::uint8_t attr, SDL_Color& paper, SDL_Color& ink) {
    const bool bright = ((attr >> 6) & 1) != 0;
    paper = zxColor((attr >> 3) & 7, bright);
    ink = zxColor(attr & 7, bright);
}

std::string resolveIntroAsset(const AssetManifest* manifest,
                              const std::string& relPath) {
    return manifest ? resolveRelativeAsset(*manifest, relPath)
                    : (std::string("assets/") + relPath);
}

const AssetManifest* gIntroManifest = nullptr;

std::vector<std::string> readUtf8Lines(const char* path) {
    std::vector<std::string> out;
    std::FILE* f = openFileUtf8(path, "rb");
    if (!f) return out;

    std::string content;
    char buf[1024];
    std::size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        content.append(buf, n);
    std::fclose(f);
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF)
        content.erase(0, 3);

    std::size_t pos = 0;
    while (pos <= content.size()) {
        const std::size_t end = content.find('\n', pos);
        std::string line = (end == std::string::npos)
                               ? content.substr(pos)
                               : content.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(std::move(line));
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return out;
}

// Шрифт ремастера не содержит псевдографику: заменяем рамку на ASCII,
// чтобы страница авторов оставалась видимой.
std::string asciiFrame(std::string line) {
    std::string out;
    for (std::size_t i = 0; i < line.size();) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (c == 0xE2 && i + 2 < line.size() &&
            (static_cast<unsigned char>(line[i + 1]) == 0x94 ||
             static_cast<unsigned char>(line[i + 1]) == 0x95)) {
            const unsigned char g = static_cast<unsigned char>(line[i + 2]);
            out += (g == 0x80) ? '-' : (g == 0x82 ? '|' : '+');
            i += 3;
        } else {
            out += line[i++];
        }
    }
    return out;
}

std::vector<std::array<std::string, 16>> loadIntroSlides() {
    std::vector<std::array<std::string, 16>> slides(36);
    const std::vector<std::string> lines =
        readUtf8Lines(resolveIntroAsset(gIntroManifest, "intro/intro_text.txt").c_str());
    int page = 0;
    int row = 0;
    for (const std::string& ln : lines) {
        if (ln == "---") {
            ++page;
            row = 0;
            if (page >= 36) break;
            continue;
        }
        if (page < 36 && row < 16) {
            slides[std::size_t(page)][std::size_t(row)] = asciiFrame(ln);
            ++row;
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
        char rel[256];
        std::snprintf(rel, sizeof(rel), "intro/%s_%d_f%d_x2.png",
                      sceneName, part, idx);
        std::string path = resolveIntroAsset(gIntroManifest, rel);
        SDL_Surface* surf = SDL_LoadPNG(path.c_str());
        if (!surf) {
            std::snprintf(rel, sizeof(rel), "intro/%s_%d_f%d.png",
                          sceneName, part, idx);
            path = resolveIntroAsset(gIntroManifest, rel);
            surf = SDL_LoadPNG(path.c_str());
        }
        if (!surf) continue;

        // Ч/б кадр -> маска чернил: бумага прозрачна, чернила белые.
        SDL_Surface* rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
        SDL_DestroySurface(surf);
        if (!rgba) continue;
        const bool locked = SDL_MUSTLOCK(rgba) ? SDL_LockSurface(rgba) : true;
        if (!locked) {
            SDL_DestroySurface(rgba);
            continue;
        }
        const SDL_PixelFormatDetails* fmt =
            SDL_GetPixelFormatDetails(rgba->format);
        for (int y = 0; y < rgba->h; ++y) {
            Uint32* row = reinterpret_cast<Uint32*>(
                static_cast<Uint8*>(rgba->pixels) + y * rgba->pitch);
            for (int x = 0; x < rgba->w; ++x) {
                Uint8 r = 0, g = 0, b = 0, a = 0;
                SDL_GetRGBA(row[x], fmt, nullptr, &r, &g, &b, &a);
                const bool isInk = (int(r) + int(g) + int(b)) < 384;
                row[x] = isInk
                             ? SDL_MapRGBA(fmt, nullptr, 255, 255, 255, 255)
                             : SDL_MapRGBA(fmt, nullptr, 255, 255, 255, 0);
            }
        }
        if (SDL_MUSTLOCK(rgba)) SDL_UnlockSurface(rgba);

        SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, rgba);
        SDL_DestroySurface(rgba);
        if (tex) {
            SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            frames[std::size_t(f)] = tex;
        }
    }
    return frames;
}

void drawZxAnimFrame(SDL_Renderer* ren, SDL_Texture* tex,
                     const SDL_FRect& dst,
                     const std::uint8_t* stripeAttrs, int stripeCount) {
    if (!ren || stripeCount <= 0) return;
    const float stripeH = dst.h / float(stripeCount);
    float texW = 0.0f;
    float texH = 0.0f;
    if (tex) SDL_GetTextureSize(tex, &texW, &texH);
    const float srcStripeH = (texH > 0.0f) ? (texH / float(stripeCount)) : 0.0f;

    for (int i = 0; i < stripeCount; ++i) {
        SDL_Color paper{};
        SDL_Color ink{};
        decodeZxAttr(stripeAttrs[i], paper, ink);
        const SDL_FRect bandDst{dst.x, dst.y + float(i) * stripeH,
                                dst.w, stripeH};
        SDL_SetRenderDrawColor(ren, paper.r, paper.g, paper.b, 255);
        SDL_RenderFillRect(ren, &bandDst);
        if (tex && texW > 0.0f && srcStripeH > 0.0f) {
            const SDL_FRect bandSrc{0.0f, float(i) * srcStripeH,
                                    texW, srcStripeH};
            SDL_SetTextureColorMod(tex, ink.r, ink.g, ink.b);
            SDL_RenderTexture(ren, tex, &bandSrc, &bandDst);
        }
    }
    if (tex) SDL_SetTextureColorMod(tex, 255, 255, 255);
}

std::vector<std::string> loadFinaleLines(bool isKung) {
    return readUtf8Lines(
        resolveIntroAsset(gIntroManifest,
                          isKung ? "intro/finale_kung.txt"
                                 : "intro/finale_human.txt").c_str());
}

// Короткие предлоги/союзы, которые нельзя отрывать от следующего слова.
bool isShortRussianPreposition(const std::string& w) {
    static const char* const kWords[] = {
        "в", "во", "на", "по", "за", "из", "от", "до", "к", "ко",
        "с", "со", "о", "об", "у", "при", "для", "без", "над", "под",
        "про"};
    for (const char* p : kWords)
        if (w == p) return true;
    return false;
}

// Переформатирует строки финала по ширине текстовой рамки.
std::vector<std::string> formatFinaleLines(
    const std::vector<std::string>& rawLines,
    br::FontAtlas& font, int textScale, float maxWidth) {
    std::vector<std::string> out;
    std::vector<std::string> paraBuf;

    auto flushPara = [&]() {
        if (paraBuf.empty()) return;
        std::string para;
        for (const std::string& ln : paraBuf) {
            if (!para.empty()) para += ' ';
            para += ln;
        }
        paraBuf.clear();

        std::vector<std::string> words;
        std::size_t pos = 0;
        while (pos < para.size()) {
            while (pos < para.size() && para[pos] == ' ') ++pos;
            if (pos >= para.size()) break;
            std::size_t end = para.find(' ', pos);
            if (end == std::string::npos) end = para.size();
            words.push_back(para.substr(pos, end - pos));
            pos = end;
        }

        std::vector<std::string> tokens;
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (i + 1 < words.size() &&
                isShortRussianPreposition(words[i])) {
                tokens.push_back(words[i] + " " + words[i + 1]);
                ++i;
            } else {
                tokens.push_back(words[i]);
            }
        }

        std::string line;
        for (const std::string& tok : tokens) {
            std::string cand = line.empty() ? tok : (line + " " + tok);
            if (!line.empty() &&
                float(font.textWidth(cand, textScale)) > maxWidth) {
                out.push_back(line);
                line = tok;
            } else {
                line = std::move(cand);
            }
        }
        if (!line.empty()) out.push_back(line);
    };

    for (const std::string& raw : rawLines) {
        const std::string ln = asciiFrame(raw);
        const std::size_t a = ln.find_first_not_of(' ');
        if (a == std::string::npos) {
            flushPara();
            out.push_back("");
            continue;
        }
        const std::size_t b = ln.find_last_not_of(' ');
        const std::string trimmed = ln.substr(a, b - a + 1);

        if (trimmed.find("+-") != std::string::npos ||
            trimmed.find('|') != std::string::npos ||
            trimmed == "---") {
            flushPara();
            out.push_back(trimmed);
            continue;
        }
        paraBuf.push_back(trimmed);
    }
    flushPara();
    return out;
}

void destroySceneTextures(std::array<SDL_Texture*, 16>& frames) {
    for (SDL_Texture*& tex : frames) {
        if (tex) SDL_DestroyTexture(tex);
        tex = nullptr;
    }
}

SDL_Texture* loadStaticTexture(SDL_Renderer* ren, const char* path) {
    SDL_Surface* surf = SDL_LoadPNG(path);
    if (!surf) return nullptr;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, surf);
    SDL_DestroySurface(surf);
    if (tex) SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    return tex;
}

enum class PlayMode {
    Forward,
    Reverse,
    PingPongFB,
    PingPongBF,
    Catapult,
    Finale
};

struct SceneStep {
    int sceneIdx;
    PlayMode mode;
    int cycles;
    int pageFirst;
    int pageCount;
    SDL_Color palette;
};

}  // namespace

void runIntro(SDL_Renderer* ren, br::FontAtlas& font, br::MusicPlayer& music,
              bool musicEnabled, const AssetManifest* manifest) {
    if (!ren) return;
    gIntroManifest = manifest;

    const std::string prevTrack = music.currentTrack();

    const auto slides = loadIntroSlides();
    auto restoreMusic = [&]() {
        if (musicEnabled && !prevTrack.empty())
            music.playWav(resolveIntroAsset(gIntroManifest,
                                         "music/" + prevTrack), true);
        else if (!musicEnabled)
            music.stop();
    };

    auto playFlickMusic = [&]() {
        if (!musicEnabled) return;
        const char* names[] = {"JAMMY45.wav", "jammy45.wav",
                               "JAMMY45_2min.wav"};
        for (const char* name : names)
            if (music.playWav(resolveIntroAsset(gIntroManifest,
                                                "music/" + std::string(name)),
                              false))
                break;
    };
    playFlickMusic();

    SDL_Texture* flickFrame =
        loadStaticTexture(
            ren, resolveIntroAsset(gIntroManifest, "intro/winflick.png").c_str());

    const SceneStep steps[] = {
        // Канонический порядок W&INTRO: 18 шагов, страницы 0..35.
        {9,  PlayMode::PingPongFB, 13, 0,  2, kPaperBlack},
        {11, PlayMode::Forward,    25, 2,  2, kPaperRed},
        {6,  PlayMode::Forward,    40, 4,  2, kPaperGreen},
        {17, PlayMode::Forward,     1, 6,  2, kPaperBlue},
        {8,  PlayMode::PingPongFB, 17, 8,  2, kPaperBlack},
        {10, PlayMode::Forward,    28, 10, 2, kPaperCyan},
        {14, PlayMode::Reverse,    84, 12, 2, kPaperYellow},
        {16, PlayMode::Forward,    80, 14, 2, kPaperBlack},
        {5,  PlayMode::PingPongFB, 26, 16, 2, kPaperYellow},
        {12, PlayMode::Forward,    32, 18, 2, kPaperCyan},
        {13, PlayMode::Forward,    65, 20, 2, kPaperBlue},
        {7,  PlayMode::Forward,    34, 22, 2, kPaperYellow},
        {0,  PlayMode::Forward,    24, 24, 2, kPaperYellow},
        {4,  PlayMode::Forward,    42, 26, 2, kPaperRed},
        {15, PlayMode::Forward,    23, 28, 2, kPaperBlack},
        {1,  PlayMode::Forward,    21, 30, 2, kPaperDarkCyan},
        {2,  PlayMode::Forward,    35, 32, 3, kPaperDarkCyan},
        {3,  PlayMode::Forward,    43, 35, 1, kPaperDarkCyan}};

    struct FrameTick {
        int frame;
        int delay;
        bool altScene;
    };

    bool quitAllScenes = false;
    for (int stepIdx = 0; stepIdx < int(sizeof(steps) / sizeof(steps[0]));
         ++stepIdx) {
        if (quitAllScenes) break;
        const SceneStep& st = steps[stepIdx];
        // Как в оригинале: музыка фильма перезапускается на PL2, PL4 и PL5.
        if (stepIdx == 8 || stepIdx == 14 || stepIdx == 16) playFlickMusic();

        auto texA = loadSceneTextures(ren, kSceneNames[st.sceneIdx]);
        std::array<SDL_Texture*, 16> texB{};
        if (st.mode == PlayMode::Finale)
            texB = loadSceneTextures(ren, kSceneNames[17]);

        std::vector<FrameTick> seq;
        const int baseDelay = (kSceneDelay[st.sceneIdx] * 3 + 1) / 2;
        if (st.mode == PlayMode::Forward) {
            for (int c = 0; c < st.cycles; ++c)
                for (int f = 0; f < 16; ++f)
                    seq.push_back({f, baseDelay, false});
        } else if (st.mode == PlayMode::Reverse) {
            for (int c = 0; c < st.cycles; ++c)
                for (int f = 15; f >= 0; --f)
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
                    const int delay = (ph.delay * 3 + 1) / 2;
                    for (int f = 0; f < 16; ++f)
                        seq.push_back({f, delay, alt});
                }
            }
        }

        std::size_t seqIdx = 0;
        int tickInFrame = 0;
        bool nextScene = false;
        Uint64 lastMs = SDL_GetTicks();
        double accumMs = 0.0;

        while (!nextScene && !quitAllScenes && seqIdx < seq.size()) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                SDL_ConvertEventToRenderCoordinates(ren, &ev);
                if (ev.type == SDL_EVENT_QUIT) {
                    quitAllScenes = true;
                } else if (ev.type == SDL_EVENT_KEY_DOWN) {
                    const SDL_Scancode sc = ev.key.scancode;
                    if (sc == SDL_SCANCODE_ESCAPE) {
                        quitAllScenes = true;
                    } else if (sc == SDL_SCANCODE_SPACE ||
                               sc == SDL_SCANCODE_RETURN ||
                               sc == SDL_SCANCODE_KP_ENTER ||
                               sc == SDL_SCANCODE_RIGHT) {
                        nextScene = true;
                    }
                } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    if (ev.button.button == SDL_BUTTON_RIGHT)
                        quitAllScenes = true;
                    else if (ev.button.button == SDL_BUTTON_LEFT)
                        nextScene = true;
                }
            }

            const Uint64 nowMs = SDL_GetTicks();
            accumMs += std::min(double(nowMs - lastMs), 200.0);
            lastMs = nowMs;
            constexpr double kTickMs = 28.0;  // +40% к длительности кадра
            while (accumMs >= kTickMs && seqIdx < seq.size()) {
                accumMs -= kTickMs;
                ++tickInFrame;
                if (tickInFrame >= seq[seqIdx].delay) {
                    tickInFrame = 0;
                    ++seqIdx;
                }
            }
            if (seqIdx >= seq.size()) break;

            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);

            const float scale = std::min(float(kWidth) / 256.0f,
                                         float(kHeight) / 192.0f);
            const float scrW = 256.0f * scale;
            const float scrH = 192.0f * scale;
            const float ox = (float(kWidth) - scrW) * 0.5f;
            const float oy = (float(kHeight) - scrH) * 0.5f;

            const SDL_FRect frameRect{ox, oy, scrW, scrH};
            if (flickFrame) {
                SDL_RenderTexture(ren, flickFrame, nullptr, &frameRect);
            } else {
                SDL_SetRenderDrawColor(ren, 28, 42, 72, 255);
                SDL_RenderFillRect(ren, &frameRect);
                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                SDL_RenderRect(ren, &frameRect);
                const std::string hdr = "ЧЁРНЫЙ ВОРОН";
                const int hdrW = font.textWidth(hdr, 2);
                font.draw(ren, ox + (scrW - float(hdrW)) * 0.5f,
                          oy + 10.0f * scale, 2, hdr,
                          SDL_Color{255, 220, 60, 255});
            }

            const SDL_FRect animRect{ox + 7.0f * scale,
                                     oy + 38.0f * scale,
                                     113.0f * scale, 146.0f * scale};
            const FrameTick cur = seq[seqIdx];
            SDL_Texture* tex = cur.altScene
                                   ? texB[std::size_t(cur.frame)]
                                   : texA[std::size_t(cur.frame)];
            const std::uint8_t stepAttr =
                kFlickColors[std::min(stepIdx, 17)];
            drawZxAnimFrame(ren, tex, animRect, &stepAttr, 1);

            const SDL_FRect textRect{ox + 127.0f * scale,
                                     oy + 38.0f * scale,
                                     121.0f * scale, 146.0f * scale};
            const SDL_Rect clipRect{int(textRect.x), int(textRect.y),
                                    int(textRect.w), int(textRect.h)};
            SDL_SetRenderClipRect(ren, &clipRect);

            int slideIdx = st.pageFirst;
            if (st.pageCount > 1) {
                const std::size_t per =
                    std::max<std::size_t>(1, seq.size() /
                                                 std::size_t(st.pageCount));
                slideIdx += std::min(st.pageCount - 1,
                                     int(seqIdx / per));
            }
            slideIdx = std::clamp(slideIdx, 0, 35);
            const auto& lines = slides[std::size_t(slideIdx)];
            // Крупный шрифт по всей высоте текстовой рамки: 13 символов
            // в строке и 16 строк. На 1280×720 это 4× (32 px), на
            // 1920×1080 — 6× (48 px). Межстрочный шаг равен высоте глифа,
            // поэтому строки не «висят» в пустоте.
            constexpr float kTopInset = 6.0f;
            const int maxByWidth = std::max(
                1, int(textRect.w /
                       float(font.textWidth("0000000000000", 1))));
            const int maxByHeight = std::max(
                1, int((textRect.h - kTopInset) /
                       float(16 * br::FontAtlas::kGlyph)));
            const int textScale = std::min(maxByWidth, maxByHeight);
            const float lineStep =
                float(br::FontAtlas::kGlyph * textScale);
            const SDL_Color ink = flickFrame ? SDL_Color{20, 20, 30, 255}
                                             : SDL_Color{235, 240, 255, 255};
            const float blockW =
                float(font.textWidth("0000000000000", textScale));
            const float blockX = textRect.x +
                                 std::max(0.0f, (textRect.w - blockW) * 0.5f);
            for (int r = 0; r < 16; ++r) {
                const std::string& ln = lines[std::size_t(r)];
                if (ln.empty()) continue;
                const float ly =
                    textRect.y + kTopInset + float(r) * lineStep;
                font.draw(ren, blockX, ly, textScale, ln, ink);
            }
            SDL_SetRenderClipRect(ren, nullptr);

            const std::string hint =
                "Space / ЛКМ — далее   Esc / ПКМ — в меню";
            const int hintW = font.textWidth(hint, 1);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 190);
            const SDL_FRect hintBg{
                (float(kWidth) - float(hintW)) * 0.5f - 8.0f,
                float(kHeight) - 20.0f, float(hintW) + 16.0f, 16.0f};
            SDL_RenderFillRect(ren, &hintBg);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            font.draw(ren, (float(kWidth) - float(hintW)) * 0.5f,
                      float(kHeight) - 16.0f, 1, hint,
                      SDL_Color{220, 225, 235, 255});
            SDL_RenderPresent(ren);
            SDL_Delay(16);
        }

        destroySceneTextures(texA);
        destroySceneTextures(texB);
    }

    if (flickFrame) SDL_DestroyTexture(flickFrame);
    restoreMusic();
}

void runFinale(SDL_Renderer* ren, br::FontAtlas& font, br::MusicPlayer& music,
               bool musicEnabled, bool isKung,
               const AssetManifest* manifest) {
    gIntroManifest = manifest;
    if (!ren) return;

    // Случайные нажатия, оставшиеся от боя и экрана конца миссии, не должны
    // мгновенно закрывать финал: сбрасываем накопленную очередь событий.
    auto drainPendingEvents = []() -> bool {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) {
                SDL_PushEvent(&ev);
                return false;
            }
        }
        return true;
    };
    constexpr Uint64 kFinaleSkipGraceMs = 500;
    if (!drainPendingEvents()) return;

    const std::string prevTrack = music.currentTrack();

    // Экран победы до титров.
    SDL_Texture* endScreen = loadStaticTexture(
        ren,
        resolveIntroAsset(gIntroManifest,
                          isKung ? "intro/w_end_k.png"
                                 : "intro/w_end_h.png").c_str());
    if (endScreen) {
        const float s = std::min(float(kWidth) / 256.0f,
                                 float(kHeight) / 192.0f);
        const SDL_FRect full{(float(kWidth) - 256.0f * s) * 0.5f,
                             (float(kHeight) - 192.0f * s) * 0.5f,
                             256.0f * s, 192.0f * s};
        const Uint64 start = SDL_GetTicks();
        const Uint64 skipArmedAt = start + kFinaleSkipGraceMs;
        bool skip = false;
        bool quitRequested = false;
        while (!skip && !quitRequested &&
               SDL_GetTicks() - start < 8000) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                SDL_ConvertEventToRenderCoordinates(ren, &ev);
                if (ev.type == SDL_EVENT_QUIT) {
                    SDL_PushEvent(&ev);
                    quitRequested = true;
                    break;
                }
                if (SDL_GetTicks() < skipArmedAt) continue;
                if (ev.type == SDL_EVENT_KEY_DOWN) {
                    if (!ev.key.repeat) skip = true;
                } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                           ev.button.button == SDL_BUTTON_LEFT) {
                    skip = true;
                }
            }
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            SDL_RenderTexture(ren, endScreen, nullptr, &full);
            SDL_RenderPresent(ren);
            SDL_Delay(16);
        }
        SDL_DestroyTexture(endScreen);
        if (quitRequested) return;
    }

    if (musicEnabled) {
        const char* names[2] = {
            isKung ? "crow_k.wav" : "crow_h.wav",
            isKung ? "CROW_K.wav" : "CROW_H.wav"};
        for (const char* name : names)
            if (music.playWav(resolveIntroAsset(gIntroManifest,
                                                "music/" + std::string(name)),
                              false))
                break;
    }

    const auto rawFinaleLines = loadFinaleLines(isKung);
    std::vector<std::string> lines;
    int cachedFinScale = -1;
    float cachedFinWidth = -1.0f;
    SDL_Texture* victFrame =
        loadStaticTexture(
            ren, resolveIntroAsset(gIntroManifest, "intro/winvict.png").c_str());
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
        } else if ((SDL_GetPerformanceCounter() % 256) >= 90) {
            for (int f = 0; f < 16; ++f) queue.push_back({0, f});
            for (int f = 0; f < 8; ++f) queue.push_back({1, f});
        } else {
            for (int f = 8; f < 16; ++f) queue.push_back({1, f});
            for (int f = 0; f < 16; ++f) queue.push_back({2, f});
        }
    };

    const int introWaitTicks = isKung ? 450 : 1400;
    const int frameDelay = isKung ? 3 : 5;

    int totalTicks = 0;
    int tickInFrame = 0;
    std::size_t qIdx = 0;
    bool running = true;
    Uint64 lastMs = SDL_GetTicks();
    double accumMs = 0.0;
    // Пока грузились кадры титров, игрок мог щёлкнуть: не считаем это
    // командой «закрыть» и даём титрам короткую паузу.
    if (!drainPendingEvents()) running = false;
    const Uint64 closeArmedAt = SDL_GetTicks() + kFinaleSkipGraceMs;

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) {
                SDL_PushEvent(&ev);
                running = false;
                break;
            }
            if (SDL_GetTicks() < closeArmedAt) continue;
            if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                if (ev.button.button == SDL_BUTTON_LEFT) {
                    running = false;
                    break;
                }
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE ||
                    sc == SDL_SCANCODE_SPACE ||
                    sc == SDL_SCANCODE_RETURN ||
                    sc == SDL_SCANCODE_KP_ENTER) {
                    running = false;
                    break;
                }
            }
        }

        const Uint64 nowMs = SDL_GetTicks();
        accumMs += std::min(double(nowMs - lastMs), 200.0);
        lastMs = nowMs;
        constexpr double kFinTickMs = 28.0;  // +40% к кадру и скроллу
        while (accumMs >= kFinTickMs) {
            accumMs -= kFinTickMs;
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

        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        const float footerH = 14.0f;
        const float availH =
            std::max(192.0f, float(kHeight) - footerH);
        const float scale = std::min(float(kWidth) / 256.0f,
                                     availH / 192.0f);
        const float scrW = 256.0f * scale;
        const float scrH = 192.0f * scale;
        const float ox = (float(kWidth) - scrW) * 0.5f;
        const float oy =
            std::max(0.0f, (availH - scrH) * 0.5f);
        const SDL_FRect frameRect{ox, oy, scrW, scrH};
        if (victFrame) {
            SDL_RenderTexture(ren, victFrame, nullptr, &frameRect);
        } else {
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
        }

        const SDL_FRect animRect{ox + 7.0f * scale, oy + 38.0f * scale,
                                 113.0f * scale, 146.0f * scale};
        const std::uint8_t monoAttr = 0x78;  // белая бумага, чёрные чернила
        if (totalTicks > introWaitTicks && !queue.empty()) {
            const FinFrame cur = queue[std::min(qIdx, queue.size() - 1)];
            SDL_Texture* t = tex[cur.scene][std::size_t(cur.frame)];
            if (t) SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST);
            drawZxAnimFrame(ren, t, animRect, &monoAttr, 1);
        } else {
            drawZxAnimFrame(ren, nullptr, animRect, &monoAttr, 1);
        }

        const int textScale = (scale >= 2.2f) ? 2 : 1;
        // Основной текст титров — на 1,5 знакоместа правее. Ширина
        // знакоместа зависит от textScale; правый запас рамки (8 исходных
        // px) не даём превысить, чтобы строки не уходили в рамку.
        const float textShiftX =
            std::min(1.5f * float(br::FontAtlas::kGlyph * textScale),
                     8.0f * scale);
        const SDL_FRect textRect{ox + 127.0f * scale + textShiftX,
                                 oy + 38.0f * scale, 121.0f * scale,
                                 146.0f * scale};
        const SDL_Rect clipRect{int(textRect.x), int(textRect.y),
                                int(textRect.w), int(textRect.h)};
        SDL_SetRenderClipRect(ren, &clipRect);

        const float maxLineW = textRect.w - 14.0f;
        if (textScale != cachedFinScale ||
            std::abs(maxLineW - cachedFinWidth) > 0.5f) {
            lines = formatFinaleLines(rawFinaleLines, font, textScale,
                                      maxLineW);
            cachedFinScale = textScale;
            cachedFinWidth = maxLineW;
        }

        if (!lines.empty()) {
            const float lineH =
                float(br::FontAtlas::textHeight(textScale)) + 6.0f;
            const float scrollPx = (float(totalTicks) / 28.0f) * lineH;
            const float totalH =
                float(lines.size()) * lineH + textRect.h;
            const float offset = std::fmod(scrollPx, totalH);
            const SDL_Color ink = victFrame ? SDL_Color{20, 20, 30, 255}
                                            : SDL_Color{240, 242, 255, 255};
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const float y = textRect.y + textRect.h - offset +
                                float(i) * lineH;
                if (y + lineH < textRect.y ||
                    y > textRect.y + textRect.h - 8.0f)
                    continue;
                if (lines[i].empty()) continue;
                const int lw = font.textWidth(lines[i], textScale);
                const float lx =
                    textRect.x + (textRect.w - float(lw)) * 0.5f;
                font.draw(ren, lx, y, textScale, lines[i], ink);
            }
        }
        SDL_SetRenderClipRect(ren, nullptr);

        const std::string hint = "Space / Esc / ЛКМ — закрыть";
        const int hintW = font.textWidth(hint, 1);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 190);
        const SDL_FRect hintBg{
            (float(kWidth) - float(hintW)) * 0.5f - 8.0f,
            float(kHeight) - 20.0f, float(hintW) + 16.0f, 16.0f};
        SDL_RenderFillRect(ren, &hintBg);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        font.draw(ren, (float(kWidth) - float(hintW)) * 0.5f,
                  float(kHeight) - 16.0f, 1, hint,
                  SDL_Color{220, 225, 235, 255});
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }

    for (int i = 0; i < 3; ++i) destroySceneTextures(tex[i]);
    if (victFrame) SDL_DestroyTexture(victFrame);

    if (musicEnabled && !prevTrack.empty())
        music.playWav(resolveIntroAsset(gIntroManifest,
                                         "music/" + prevTrack), true);
    else if (!musicEnabled)
        music.stop();
}

}  // namespace br
