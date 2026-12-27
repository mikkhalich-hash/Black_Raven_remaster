// render/font — сборка атласа шрифта и вывод строк.
//
// Подробное описание — в render/font.h.
//
// Зависимости: SDL3.
// Потокобезопасность: не требуется.
#include "render/font.h"

#include <cmath>
#include <cstddef>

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

// Инвертирует RGBA-поверхность шрифта. Подробное описание — в font.h.
bool invertFontSurface(SDL_Surface* surf) {
    if (!surf || surf->format != SDL_PIXELFORMAT_RGBA32) return false;
    if (SDL_MUSTLOCK(surf) && !SDL_LockSurface(surf)) return false;
    const SDL_PixelFormatDetails* fmt =
        SDL_GetPixelFormatDetails(surf->format);
    if (!fmt) {
        if (SDL_MUSTLOCK(surf)) SDL_UnlockSurface(surf);
        return false;
    }
    for (int y = 0; y < surf->h; ++y) {
        Uint32* row = reinterpret_cast<Uint32*>(
            static_cast<Uint8*>(surf->pixels) + std::size_t(y) * surf->pitch);
        for (int x = 0; x < surf->w; ++x) {
            Uint8 r = 0;
            Uint8 g = 0;
            Uint8 b = 0;
            Uint8 a = 0;
            SDL_GetRGBA(row[x], fmt, nullptr, &r, &g, &b, &a);
            // Файл — чёрные чернила на белом фоне. Чернила делаем белыми
            // непрозрачными, фон — прозрачным: alpha = 255 - яркость.
            // Яркость считается по RGB; альфа файла (обычно 255) не важна.
            (void)a;
            const int lum = (int(r) + int(g) + int(b)) / 3;
            row[x] = SDL_MapRGBA(fmt, nullptr, 255, 255, 255,
                                 Uint8(255 - lum));
        }
    }
    if (SDL_MUSTLOCK(surf)) SDL_UnlockSurface(surf);
    return true;
}

// Загружает PNG-атлас шрифта. Подробное описание — в font.h.
bool FontAtlas::load(SDL_Renderer* ren, const std::string& path) {
    destroy();
    if (!ren) return false;

    SDL_Surface* raw = SDL_LoadPNG(path.c_str());
    if (!raw) return false;
    SDL_Surface* surf = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    if (!surf) return false;

    // Ширина фиксирована: 16 глифов в ряд по 40 px (32 px глиф + бордюр 4).
    // Высота кратна стороне ячейки; число глифов = (w/40) * (h/40).
    const bool sizeOk = surf->w == kCols * kCell && surf->h > 0 &&
                        surf->h % kCell == 0;
    if (!sizeOk) {
        SDL_DestroySurface(surf);
        return false;
    }
    if (!invertFontSurface(surf)) {
        SDL_DestroySurface(surf);
        return false;
    }

    int slots = (surf->w / kCell) * (surf->h / kCell);
    if (slots > kCharCount) slots = kCharCount;
    count_ = slots;
    rows_ = surf->h / kCell;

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

    // Строка в заданной системе координат: origin — левый верхний угол,
    // cellW/cellH — размер одного глифа на экране.
    auto drawAt = [&](float originX, float originY, float cellW, float cellH) {
        float cx = originX;
        for (std::size_t i = 0; i < text.size();) {
            int len = utf8Len(static_cast<unsigned char>(text[i]));
            if (i + std::size_t(len) > text.size()) len = int(text.size() - i);
            const std::string ch = text.substr(i, std::size_t(len));
            i += std::size_t(len);

            const int g = glyphIndex(ch);
            if (g >= 0 && g < count_) {
                const SDL_FRect src{
                    float((g % kCols) * kCell + kPad),
                    float((g / kCols) * kCell + kPad),
                    float(kTexGlyph), float(kTexGlyph)};
                const SDL_FRect dst{cx, originY, cellW, cellH};
                SDL_RenderTexture(ren, tex_, &src, &dst);
            }
            cx += cellW;
        }
    };

    float sx = 1.0f;
    float sy = 1.0f;
    float offX = 0.0f;
    float offY = 0.0f;
    int lw = 0;
    int lh = 0;
    SDL_RendererLogicalPresentation mode = SDL_LOGICAL_PRESENTATION_DISABLED;
    SDL_GetRenderLogicalPresentation(ren, &lw, &lh, &mode);
    // Точный прямоугольник, который SDL использует для logical presentation.
    // Раньше здесь считался offX/offY по текущему output size; при letterbox
    // (нестандартное окно или дробный ui_scale) output size уже не включает
    // чёрные поля, из-за чего текст уезжал относительно плашек и рамок.
    SDL_FRect presentation{};
    if (mode != SDL_LOGICAL_PRESENTATION_DISABLED && lw > 0 && lh > 0 &&
        SDL_GetRenderLogicalPresentationRect(ren, &presentation) &&
        presentation.w > 0.0f && presentation.h > 0.0f) {
        sx = presentation.w / float(lw);
        sy = presentation.h / float(lh);
        offX = presentation.x;
        offY = presentation.y;
    }
    const auto nearInt = [](float v) {
        return std::fabs(v - std::round(v)) < 0.01f;
    };
    const bool physical = mode != SDL_LOGICAL_PRESENTATION_DISABLED &&
                          sx > 0.0f && sy > 0.0f &&
                          (!nearInt(sx) || !nearInt(sy));

    if (!physical) {
        // Целочисленный масштаб: обычный логический путь, NEAREST.
        SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
        drawAt(x, y, float(kGlyph * scale), float(kGlyph * scale));
    } else {
        // Нецелый масштаб (125/150 % или DPI): логическая строка глифа
        // не делится нацело, и NEAREST дублирует строки растра — «полоски».
        // На время строки отключаем logical presentation и рисуем в
        // физических пикселях с LINEAR (SDL разрешает это внутри кадра).
        SDL_Rect clip{};
        const bool clipOn = SDL_RenderClipEnabled(ren);
        if (clipOn) SDL_GetRenderClipRect(ren, &clip);

        // Запоминаем состояние рендерера целиком: этот путь меняет viewport,
        // render scale и logical presentation. Карта редактора рисуется во
        // вложенном viewport, поэтому потеря его origin или scale сдвигает
        // всё, что рисуется после текста (рамку под курсором, юнитов,
        // выделение), вверх-влево.
        const bool viewportSet = SDL_RenderViewportSet(ren);
        SDL_Rect viewport{};
        if (viewportSet) SDL_GetRenderViewport(ren, &viewport);
        float oldScaleX = 1.0f;
        float oldScaleY = 1.0f;
        SDL_GetRenderScale(ren, &oldScaleX, &oldScaleY);
        // Начало viewport в физических пикселях: x/y и clip заданы
        // относительно viewport в логических координатах.
        const float viewportPx =
            viewportSet ? float(viewport.x) * sx : 0.0f;
        const float viewportPy =
            viewportSet ? float(viewport.y) * sy : 0.0f;

        SDL_SetRenderLogicalPresentation(ren, 0, 0,
                                         SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_SetRenderViewport(ren, nullptr);
        SDL_SetRenderScale(ren, 1.0f, 1.0f);
        if (clipOn) {
            const SDL_Rect pc{
                int(std::lround(viewportPx + offX + float(clip.x) * sx)),
                int(std::lround(viewportPy + offY + float(clip.y) * sy)),
                int(std::lround(float(clip.w) * sx)),
                int(std::lround(float(clip.h) * sy))};
            SDL_SetRenderClipRect(ren, &pc);
        }
        SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_LINEAR);
        drawAt(viewportPx + offX + x * sx,
               viewportPy + offY + y * sy,
               float(kGlyph) * float(scale) * sx,
               float(kGlyph) * float(scale) * sy);

        SDL_SetRenderClipRect(ren, nullptr);
        SDL_SetRenderLogicalPresentation(ren, lw, lh, mode);
        SDL_SetRenderScale(ren, oldScaleX, oldScaleY);
        SDL_SetRenderViewport(ren, viewportSet ? &viewport : nullptr);
        if (clipOn) SDL_SetRenderClipRect(ren, &clip);
        SDL_SetTextureScaleMode(tex_, SDL_SCALEMODE_NEAREST);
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
