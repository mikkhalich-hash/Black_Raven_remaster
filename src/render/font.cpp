// render/font — сборка атласа шрифта и вывод строк.
//
// Подробное описание — в render/font.h.
//
// Зависимости: SDL3, <cstdio>, <vector>.
// Потокобезопасность: не требуется.
#include "render/font.h"

#include "core/file_io.h"

#include <cstdint>
#include <cstdio>
#include <vector>

namespace br {

namespace {

// Таблица символов шрифта в порядке глифов (из WTASKTXT.CPP).
// Здесь только то, что реально используется в интерфейсе редактора;
// для неизвестного символа выводится пробел.
struct GlyphChar {
    const char* utf8;
};

// Список символов по номерам глифов. Индекс в массиве = номер глифа.
const char* const kChars[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", " ", "_",
    "А", "Б", "В", "Г", "Д", "Е", "Ж", "З", "И", "Й", "К", "Л", "М",
    "Н", "О", "П", "Р", "С", "Т", "У", "Ф", "Х", "Ц", "Ч", "Ш", "Щ",
    "Ь", "Ы", "Э", "Ю", "Я", ":", "?", ".", ",", "!",
    "а", "б", "в", "г", "д", "е", "ж", "з", "и", "й", "к", "л", "м",
    "н", "о", "п", "р", "с", "т", "у", "ф", "х", "ц", "ч", "ш", "щ",
    "ь", "ы", "ъ", "э", "ю", "я", "ё",
    "N", "R", "S", "I", "F", "Y", "(", ")", "%", "/", "-",
    "^", "^", "^", "^", "*", "'",
    "a", "b", "c", "D", "d", "e", "f", "g", "h", "<", ">", "G", "J", "L",
    "U",
    "A", "B", "C", "E", "H", "K", "M", "O", "P", "Q", "T", "V", "W", "X", "Z",
    "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w",
    "x", "y", "z",
    "+", "=", "[", "]", "\"", "&", "#", "—",
    "~", "Ё", "Ъ", "–", "−", "«", "»", "№", ";", "…",
};
constexpr int kCharCount = int(sizeof(kChars) / sizeof(kChars[0]));

// Длина символа UTF-8 в байтах по первому байту.
int utf8Len(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) return 2;
    if ((c & 0xF0) == 0xE0) return 3;
    if ((c & 0xF8) == 0xF0) return 4;
    return 1;
}

}  // namespace

FontAtlas::~FontAtlas() { destroy(); }

void FontAtlas::destroy() {
    if (tex_) {
        SDL_DestroyTexture(tex_);
        tex_ = nullptr;
    }
    count_ = 0;
    rows_ = 0;
}

int FontAtlas::glyphIndex(const std::string& ch) {
    for (int i = 0; i < kCharCount; ++i) {
        if (ch == kChars[i]) return i;
    }
    return -1;
}

// Загружает шрифт и собирает текстуру. Подробное описание — в font.h.
bool FontAtlas::load(SDL_Renderer* ren, const std::string& path) {
    destroy();
    if (!ren) return false;

    FILE* f = openFileUtf8(path, "rb");
    if (!f) return false;
    std::vector<std::uint8_t> raw;
    std::uint8_t chunk[1024];
    std::size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        raw.insert(raw.end(), chunk, chunk + n);
    std::fclose(f);

    if (raw.empty() || raw.size() % kGlyph != 0) return false;
    count_ = int(raw.size() / kGlyph);
    if (count_ > kCharCount) count_ = kCharCount;

    rows_ = (count_ + kCols - 1) / kCols;
    const int w = kCols * kGlyph;
    const int h = rows_ * kGlyph;

    SDL_Surface* surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_ARGB8888);
    if (!surf) return false;

    const Uint32 ink = 0xFFFFFFFFu;
    const Uint32 clear = 0x00000000u;

    for (int g = 0; g < count_; ++g) {
        const int baseX = (g % kCols) * kGlyph;
        const int baseY = (g / kCols) * kGlyph;
        for (int y = 0; y < kGlyph; ++y) {
            Uint32* row = static_cast<Uint32*>(static_cast<void*>(
                static_cast<Uint8*>(surf->pixels) + (baseY + y) * surf->pitch));
            const std::uint8_t bits = raw[std::size_t(g) * kGlyph + y];
            for (int x = 0; x < kGlyph; ++x) {
                // Нарисованное — нулевые биты, как в спрайтах игры.
                const bool on = (bits & (0x80 >> x)) == 0;
                row[baseX + x] = on ? ink : clear;
            }
        }
    }

    tex_ = SDL_CreateTextureFromSurface(ren, surf);
    SDL_DestroySurface(surf);
    if (!tex_) return false;

    SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex_, SDL_BLENDMODE_BLEND);
    return true;
}

// Рисует строку. Подробное описание — в font.h.
void FontAtlas::draw(SDL_Renderer* ren, float x, float y, int scale,
                     const std::string& text, SDL_Color color) {
    if (!tex_ || scale <= 0) return;
    if (scale < 1) scale = 1;

    SDL_SetTextureColorMod(tex_, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(tex_, color.a);

    float cx = x;
    for (std::size_t i = 0; i < text.size();) {
        int len = utf8Len(static_cast<unsigned char>(text[i]));
        if (i + std::size_t(len) > text.size()) len = int(text.size() - i);
        const std::string ch = text.substr(i, std::size_t(len));
        i += std::size_t(len);

        const int g = glyphIndex(ch);
        if (g >= 0 && g < count_) {
            const SDL_FRect src{float((g % kCols) * kGlyph),
                                float((g / kCols) * kGlyph),
                                float(kGlyph), float(kGlyph)};
            const SDL_FRect dst{cx, y, float(kGlyph * scale), float(kGlyph * scale)};
            SDL_RenderTexture(ren, tex_, &src, &dst);
        }
        cx += float(kGlyph * scale);
    }

    SDL_SetTextureColorMod(tex_, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex_, 255);
}

int FontAtlas::textWidth(const std::string& text, int scale) const {
    int n = 0;
    for (std::size_t i = 0; i < text.size();) {
        int len = utf8Len(static_cast<unsigned char>(text[i]));
        if (i + std::size_t(len) > text.size()) len = int(text.size() - i);
        i += std::size_t(len);
        ++n;
    }
    return n * kGlyph * scale;
}

std::string FontAtlas::fitText(const std::string& text, float maxWidth,
                               int scale, std::size_t minChars) const {
    if (maxWidth <= 0.0f || scale <= 0) return {};
    std::string out;
    std::size_t chars = 0;
    for (std::size_t i = 0; i < text.size();) {
        int len = utf8Len(static_cast<unsigned char>(text[i]));
        if (i + std::size_t(len) > text.size())
            len = int(text.size() - i);
        const std::string next = out + text.substr(i, std::size_t(len));
        if (chars >= minChars &&
            float(textWidth(next, scale)) > maxWidth)
            break;
        out = next;
        i += std::size_t(len);
        ++chars;
    }
    return out;
}

}  // namespace br
