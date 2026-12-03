// render/units — атлас всех кадров спрайтов юнитов.
//
// Каталог (core/units.h) задаёт, сколько кадров у каждого типа; атлас
// раскладывает их подряд в сетке ячеек 24×24. Крупные юниты (24×24) занимают
// ячейку целиком, обычные (16×16, 16×24) прижимаются к её низу, чтобы стоять
// на клетке карты.
//
// Тело юнита белое непрозрачное, фон прозрачный — оттенок задаётся при выводе
// через SDL_SetTextureColorMod.
//
// Зависимости: SDL3, core/sprites.h, core/units.h.
// Потокобезопасность: не требуется.
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/sprites.h"
#include "core/units.h"

namespace br {

// Атлас юнитов.
class UnitAtlas {
public:
    static constexpr int kCell = 24;   // сторона ячейки в пикселях
    static constexpr int kCols = 16;   // ячеек в ряду

    UnitAtlas() = default;
    ~UnitAtlas();

    UnitAtlas(const UnitAtlas&) = delete;
    UnitAtlas& operator=(const UnitAtlas&) = delete;

    // Собирает текстуру со всеми кадрами всех типов.
    //
    // Логика:
    //   1. Считается суммарное число кадров и раскладка: base[type] — индекс
    //      первого кадра типа в общей сетке.
    //   2. Для каждого типа и кадра рисуется спрайт: тело белое, фон прозрачный.
    //   3. Текстура создаётся с NEAREST-фильтром, чтобы зум был чётким.
    //
    // Внешние спрайты: если в каталоге overrideDir лежит <id>.png, он
    // заменяет спрайты этого типа целиком — с любыми цветами и прозрачностью.
    // В PNG должно быть столько кадров подряд, сколько нужно типу
    // (totalFrames), иначе файл игнорируется с сообщением в stdout.
    //
    // Ориентация: сверено с исходными TIF автора (WHUM1/WHUM2) — совпадение
    // попиксельное, переворот не нужен; параметр flipY оставлен для проверок.
    //
    // Вход:
    //   ren — рендерер; catalog — каталог типов; sheets — загруженные листы;
    //   flipY — перевернуть по вертикали (по умолчанию нет).
    // Выход: true при успехе, false при ошибке SDL.
    // Побочные эффекты: создаёт текстуру, прежняя освобождается.
    bool build(SDL_Renderer* ren, const UnitCatalog& catalog,
               const UnitSheets& sheets, bool flipY = false,
               const std::string& overrideDir = std::string());

    // Область кадра в атласе.
    //
    // Вход: typeId — номер типа; frame — номер кадра (приводится к frames).
    // Выход: прямоугольник-источник 24×24; для неизвестного типа — нулевая
    //   область (пустая текстура не рисуется).
    SDL_FRect srcRect(int typeId, int frame) const;

    // Заменён ли тип внешним PNG. Для таких кадров игра не заливает
    // фон клетки и не тонирует тело: цвета уже в файле.
    bool isExternal(int typeId) const;

    SDL_Texture* texture() const { return tex_; }

    // Текстура под палитру стороны (0 — базовая, без тонировки).
    //
    // Вход: owner — владелец 0..3.
    // Выход: тонированный вариант атласа или базовая текстура.
    SDL_Texture* texture(int owner) const;

    bool valid() const { return tex_ != nullptr; }

    // Освобождает текстуру. Вызывать до уничтожения рендерера.
    void destroy();

private:
    SDL_Texture* tex_ = nullptr;
    // Тонированные варианты по палитрам сторон (0 — сама tex_).
    std::vector<SDL_Texture*> texPal_;
    int rows_ = 0;
    int total_ = 0;
    std::vector<int> base_;   // индекс первого кадра типа в сетке
    std::vector<int> frames_; // число кадров по типу
    std::vector<char> external_;  // тип заменён внешним PNG
};

}  // namespace br
