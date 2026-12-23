#include "editor/help_overlay.h"

#include <array>
#include <string>

#include "render/font.h"

namespace ed {

namespace {

const std::array<const char*, 14> kLeftKeys = {
    "ЛКМ / ПКМ - рисовать / пипетка или убрать",
    "Tab - местность / юниты / здания / зоны / триггеры",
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

const std::array<const char*, 9> kRightKeys = {
    "Зоны: ЛКМ протяжка - создать или изменить",
    "ПКМ - выбрать зону, R - сторона, Delete - удалить",
    "Триггеры: Insert - создать новый",
    "Q - условие, E - действие, Z - зона",
    "R - сторона, C - количество, T - тики",
    "Delete - удалить выбранный триггер",
    "Колесо мыши - палитра",
    "Ctrl+колесо мыши - масштаб под курсором",
    "Esc - закрыть справку",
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

}  // namespace ed
