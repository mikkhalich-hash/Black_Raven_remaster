#include "editor/help_overlay.h"

#include <array>
#include <string>

#include "render/font.h"

namespace ed {

namespace {

const std::array<const char*, 14> kLeftKeys = {
    "ЛКМ / ПКМ - рисовать / пипетка или убрать",
    "Tab или Alt+1..5 - режимы; верхние кнопки - команды",
    "WASD или стрелки - камера, +/- - зум, F - вписать",
    "Ctrl+Z / Ctrl+Shift+Z или Ctrl+Y - отмена / повтор",
    "Ctrl+S / Ctrl+Shift+S - сохранить / сохранить как",
    "Ctrl+O / Ctrl+N - открыть / новая карта",
    "1 / 2 / 3 - сторона юнита: игрок / враг / пленный",
    "G - заливка; Shift+ЛКМ - выделение; Ctrl+A - вся карта",
    "Ctrl+C / Ctrl+X / Ctrl+V - копировать / вырезать / вставить",
    "I / O - уровень / направление юнита под курсором",
    "",
    "F2 - изменить размер карты",
    "F5/F6/F7 - скрыть или показать юнитов, здания, зоны",
    "Shift+F5/F6/F7 - запретить правку юнитов, зданий, рельефа",
};

const std::array<const char*, 12> kRightKeys = {
    "Зоны: ЛКМ протяжка - создать или изменить",
    "ПКМ - выбрать зону, R - сторона, Delete - удалить",
    "Триггеры: Insert - создать новый",
    "Q - условие, E - действие, Z - зона",
    "R - сторона, C - количество, T - тики",
    "Delete - удалить выбранный триггер",
    "N - имя зоны/триггера, M - текст сообщения триггера",
    "Колесо мыши - палитра",
    "Ctrl+колесо мыши - масштаб под курсором",
    "Esc - закрыть справку",
    "F8 - проверить карту и открыть список проблем",
    "Ctrl+1..4 - вкладки Инспектор/Палитра/Слои/Проблемы",
};

}  // namespace

void drawHelpOverlay(SDL_Renderer* ren, br::FontAtlas& font) {
    const SDL_FRect box{150.0f, 70.0f, 980.0f, 590.0f};
    SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 220, 190, 80, 255);
    SDL_RenderRect(ren, &box);
    if (!font.valid()) return;

    font.draw(ren, 180.0f, 92.0f, 2, "ГОРЯЧИЕ КЛАВИШИ",
              SDL_Color{255, 220, 60, 255});
    font.draw(ren, 180.0f, 125.0f, 1,
              "F1 - открыть или закрыть эту справку",
              SDL_Color{150, 210, 170, 255});

    float y = 160.0f;
    for (const char* line : kLeftKeys) {
        font.draw(ren, 180.0f, y, 1, line,
                  SDL_Color{230, 232, 240, 255});
        y += 18.0f;
    }
    y = 160.0f;
    for (const char* line : kRightKeys) {
        font.draw(ren, 660.0f, y, 1, line,
                  SDL_Color{230, 232, 240, 255});
        y += 18.0f;
    }

    font.draw(ren, 180.0f, 602.0f, 1,
              "Изменения сохраняются в .brmap; внешняя миссия - в missions/<id>.json",
              SDL_Color{210, 215, 230, 255});
    font.draw(ren, 180.0f, 622.0f, 1,
              "Несохранённые правки подтверждаются при открытии, создании и выходе",
              SDL_Color{170, 180, 195, 255});
}

void drawResizeOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                       int oldWidth, int oldHeight, int newWidth,
                       int newHeight, const std::string& message) {
    const SDL_FRect box{330.0f, 210.0f, 620.0f, 270.0f};
    SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 220, 190, 80, 255);
    SDL_RenderRect(ren, &box);
    if (!font.valid()) return;
    font.draw(ren, 360.0f, 230.0f, 2, "РАЗМЕР КАРТЫ",
              SDL_Color{255, 220, 60, 255});
    font.draw(ren, 360.0f, 270.0f, 1,
              "Было: " + std::to_string(oldWidth) + "x" +
                  std::to_string(oldHeight),
              SDL_Color{210, 215, 230, 255});
    font.draw(ren, 360.0f, 292.0f, 2,
              "Новый: " + std::to_string(newWidth) + "x" +
                  std::to_string(newHeight),
              SDL_Color{255, 230, 110, 255});
    font.draw(ren, 360.0f, 330.0f, 1,
              "Стрелки: изменить; Shift+стрелка: +-8",
              SDL_Color{230, 232, 240, 255});
    font.draw(ren, 360.0f, 350.0f, 1,
              "Enter - применить, Esc - отменить",
              SDL_Color{150, 210, 170, 255});
    font.draw(ren, 360.0f, 378.0f, 1,
              "Сжатие запрещено, если за границей остаются объекты",
              SDL_Color{210, 180, 150, 255});
    if (!message.empty())
        font.draw(ren, 360.0f, 400.0f, 1, font.fitText(message, 560.0f, 1),
                  SDL_Color{255, 150, 120, 255});
    // Зелёная/красная рамка будущей карты в мировых координатах
    // рисуется в drawScene; этот бокс только текстовая часть.
}

void drawProblemsOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                         const std::vector<std::string>& problems) {
    const SDL_FRect box{150.0f, 80.0f, 980.0f, 560.0f};
    SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 220, 190, 80, 255);
    SDL_RenderRect(ren, &box);
    if (!font.valid()) return;
    font.draw(ren, 180.0f, 100.0f, 2, "ПРОБЛЕМЫ КАРТЫ",
              SDL_Color{255, 220, 60, 255});
    font.draw(ren, 180.0f, 132.0f, 1,
              "F8 или Esc - закрыть; ошибки блокируют сохранение",
              SDL_Color{150, 210, 170, 255});
    float y = 170.0f;
    std::size_t shown = 0;
    for (const std::string& problem : problems) {
        if (shown >= 18) break;
        const bool error = problem.rfind("ОШИБКА", 0) == 0;
        font.draw(ren, 180.0f, y, 1,
                  font.fitText(problem, 900.0f, 1),
                  error ? SDL_Color{255, 150, 120, 255}
                        : SDL_Color{230, 232, 240, 255});
        y += 18.0f;
        ++shown;
    }
    if (problems.size() > shown)
        font.draw(ren, 180.0f, y + 6.0f, 1,
                  "Ещё " + std::to_string(problems.size() - shown) +
                      " сообщений...",
                  SDL_Color{210, 215, 230, 255});
}

void drawTextEditOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                         const std::string& title, const std::string& text,
                         const std::string& error) {
    const SDL_FRect box{280.0f, 240.0f, 720.0f, 220.0f};
    SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 220, 190, 80, 255);
    SDL_RenderRect(ren, &box);
    if (!font.valid()) return;
    font.draw(ren, 310.0f, 262.0f, 2, title,
              SDL_Color{255, 220, 60, 255});
    const SDL_FRect field{310.0f, 310.0f, 660.0f, 34.0f};
    SDL_SetRenderDrawColor(ren, 22, 24, 32, 255);
    SDL_RenderFillRect(ren, &field);
    SDL_SetRenderDrawColor(ren, 150, 180, 220, 255);
    SDL_RenderRect(ren, &field);
    font.draw(ren, 318.0f, 323.0f, 2, font.fitText(text, 620.0f, 2),
              SDL_Color{230, 232, 240, 255});
    font.draw(ren, 310.0f, 362.0f, 1,
              "Ввод с клавиатуры; Backspace - удалить, Enter - принять, Esc - отмена",
              SDL_Color{150, 200, 170, 255});
    if (!error.empty())
        font.draw(ren, 310.0f, 388.0f, 1, font.fitText(error, 620.0f, 1),
                  SDL_Color{255, 150, 120, 255});
}

}  // namespace ed
