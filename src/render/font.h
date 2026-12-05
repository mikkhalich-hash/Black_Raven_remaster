// render/font — вывод текста шрифтом самой игры.
//
// Шрифт лежит в assets/data/wfont.fnt: 114 глифов по 8 байт, 8×8 пикселей,
// бит 0x80 — левый пиксель строки. Как и в спрайтах, нарисованное — это
// НУЛЕВЫЕ биты, единицы образуют фон, поэтому при сборке атласа маска
// инвертируется.
//
// Порядок символов совпадает с таблицей из WTASKTXT.CPP (см.
// port/assets/data/tasks/font_table.json): цифры, пробел, подчёркивание,
// заглавные без «Ъ», знаки, строчные, немного латиницы.
//
// Зависимости: SDL3.
// Потокобезопасность: не требуется.
#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace br {

// Атлас шрифта и вывод строк.
class FontAtlas {
public:
    static constexpr int kGlyph = 8;    // сторона глифа
    static constexpr int kCols = 16;    // глифов в ряду

    FontAtlas() = default;
    ~FontAtlas();

    FontAtlas(const FontAtlas&) = delete;
    FontAtlas& operator=(const FontAtlas&) = delete;

    // Загружает шрифт и собирает текстуру.
    //
    // Логика:
    //   1. Файл читается целиком; число глифов = размер / 8.
    //   2. Для каждого глифа пиксель «чернил» — там, где бит РАВЕН НУЛЮ.
    //   3. Рисуется белым непрозрачным, фон прозрачный: цвет задаётся
    //      при выводе через SDL_SetTextureColorMod.
    //
    // Вход: ren — рендерер; path — путь к wfont.fnt.
    // Выход: true при успехе; false при ошибке файла или SDL.
    bool load(SDL_Renderer* ren, const std::string& path);

    // Рисует строку.
    //
    // Вход:
    //   ren  — рендерер; x, y — левый верхний угол;
    //   scale — увеличение глифа (1 = 8×8 пикселей);
    //   text — строка в UTF-8 (кириллица поддерживается);
    //   color — цвет текста.
    // Выход: нет.
    // Ошибки: неизвестные символы рисуются как пробел.
    void draw(SDL_Renderer* ren, float x, float y, int scale, const std::string& text,
              SDL_Color color);

    // Ширина строки в пикселях при заданном масштабе.
    int textWidth(const std::string& text, int scale) const;

    // Обрезает UTF-8 строку по границам символов под maxWidth пикселей.
    std::string fitText(const std::string& text, float maxWidth, int scale,
                        std::size_t minChars = 1) const;

    // Высота строки в пикселях.
    static int textHeight(int scale) { return kGlyph * scale; }

    bool valid() const { return tex_ != nullptr; }
    void destroy();

private:
    // Номер глифа по символу UTF-8; -1, если символа нет в шрифте.
    static int glyphIndex(const std::string& ch);

    SDL_Texture* tex_ = nullptr;
    int count_ = 0;
    int rows_ = 0;
};

}  // namespace br
