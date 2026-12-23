#include "editor/ui_shell.h"

#include <string>

#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/layout.h"
#include "editor/operations.h"
#include "editor/ui_model.h"
#include "editor/ui_theme.h"
#include "render/font.h"

namespace ed {

namespace {

const char* actionLabel(TopAction action) {
    switch (action) {
        case TopAction::Undo: return "Отменить";
        case TopAction::Redo: return "Повторить";
        case TopAction::Save: return "Сохранить";
        case TopAction::Help: return "Справка";
        case TopAction::Problems: return "Проблемы";
        default: return "";
    }
}

void drawCenteredText(SDL_Renderer* ren, br::FontAtlas& font,
                      const SDL_FRect& r, const std::string& text,
                      SDL_Color color) {
    if (!font.valid()) return;
    const int width = font.textWidth(text, 1);
    font.draw(ren, r.x + (r.w - float(width)) / 2.0f,
              r.y + (r.h - 8.0f) / 2.0f, 1, text, color);
}

struct LayerRowInfo {
    const char* name;
    bool hasVisibility;
    bool hasLock;
};

constexpr LayerRowInfo kLayerRows[4] = {
    {"Рельеф", false, true},
    {"Юниты", true, true},
    {"Здания", true, true},
    {"Зоны", true, false},
};

void layerControlRects(const SDL_FRect& area, int row, SDL_FRect& visible,
                       SDL_FRect& lock) {
    const float y = area.y + 34.0f + float(row) * 20.0f;
    visible = SDL_FRect{area.x + area.w - 62.0f, y - 4.0f, 26.0f, 16.0f};
    lock = SDL_FRect{area.x + area.w - 30.0f, y - 4.0f, 26.0f, 16.0f};
}

}  // namespace

bool topActionEnabled(TopAction action) {
    if (action == TopAction::Undo) return gEdit.doc.canUndo();
    if (action == TopAction::Redo) return gEdit.doc.canRedo();
    return action != TopAction::Count;
}

int hitRightTab(float x, float y) {
    SDL_FRect tabs[kRightTabCount];
    rightTabRects(tabs);
    for (int i = 0; i < kRightTabCount; ++i)
        if (x >= tabs[i].x && x < tabs[i].x + tabs[i].w &&
            y >= tabs[i].y && y < tabs[i].y + tabs[i].h)
            return i;
    return -1;
}

int hitLayerControl(float x, float y, bool* isLock) {
    SDL_FRect pal = paletteRect();
    for (int row = 0; row < 4; ++row) {
        SDL_FRect vis, lock;
        layerControlRects(pal, row, vis, lock);
        const auto inside = [x, y](const SDL_FRect& r) {
            return x >= r.x && x < r.x + r.w && y >= r.y &&
                   y < r.y + r.h;
        };
        if (kLayerRows[row].hasVisibility && inside(vis)) {
            if (isLock) *isLock = false;
            return row;
        }
        if (kLayerRows[row].hasLock && inside(lock)) {
            if (isLock) *isLock = true;
            return row;
        }
    }
    return -1;
}

void toggleLayerControl(int layer, bool lock) {
    if (layer == 0 && lock) gEdit.lockTerrain = !gEdit.lockTerrain;
    if (layer == 1) {
        if (lock) gEdit.lockUnits = !gEdit.lockUnits;
        else gEdit.showUnits = !gEdit.showUnits;
    }
    if (layer == 2) {
        if (lock) gEdit.lockBuildings = !gEdit.lockBuildings;
        else gEdit.showBuildings = !gEdit.showBuildings;
    }
    if (layer == 3 && !lock) gEdit.showZones = !gEdit.showZones;
}

void drawRightTabs(SDL_Renderer* ren, br::FontAtlas& font) {
    SDL_FRect tabs[kRightTabCount];
    rightTabRects(tabs);
    const char* labels[kRightTabCount] = {"Инсп", "Палитра", "Слои",
                                          "Пробл"};
    for (int i = 0; i < kRightTabCount; ++i) {
        const bool active =
            int(gEdit.rightTab) == i && i < 3;
        const bool hovered = i == gEdit.hoverRightTab;
        SDL_SetRenderDrawColor(ren, active ? 60 : (hovered ? 52 : 38),
                               active ? 78 : (hovered ? 62 : 42),
                               active ? 108 : (hovered ? 82 : 56), 255);
        SDL_RenderFillRect(ren, &tabs[i]);
        SDL_SetRenderDrawColor(ren, active ? 255 : 90, active ? 220 : 96,
                               active ? 0 : 120, 255);
        SDL_RenderRect(ren, &tabs[i]);
        drawCenteredText(ren, font, tabs[i], labels[i],
                         active ? ui::kTextPrimary : ui::kTextMuted);
    }
}

void drawRightTabContent(SDL_Renderer* ren, br::FontAtlas& font,
                         const SDL_FRect& area) {
    if (!font.valid()) return;
    SDL_SetRenderDrawColor(ren, 22, 24, 32, 255);
    SDL_RenderFillRect(ren, &area);
    float y = area.y + 8.0f;
    auto line = [&](const std::string& text, SDL_Color color) {
        font.draw(ren, area.x + 8.0f, y, 1,
                  font.fitText(text, area.w - 16.0f, 1), color);
        y += 16.0f;
    };
    if (gEdit.rightTab == RightTab::Inspector) {
        line("ИНСПЕКТОР", ui::kTextAccent);
        line(std::string("Режим: ") + editorModeLabel(gEdit.mode),
             ui::kTextPrimary);
        if (gEdit.mode == ModeTerrain)
            line("Тайл: " + std::to_string(gEdit.brush), ui::kTextPrimary);
        else if (gEdit.mode == ModeUnits)
            line("Тип: " + std::to_string(gEdit.unitType) +
                     "  сторона: " + std::to_string(gEdit.unitSide),
                 ui::kTextPrimary);
        else if (gEdit.mode == ModeBuildings)
            line("Здание: " + std::to_string(gEdit.buildType),
                 ui::kTextPrimary);
        else if (gEdit.mode == ModeZones)
            line("Зон: " + std::to_string(gEdit.doc.mission.zones.size()) +
                     "  выбрана: " + std::to_string(gEdit.selectedZone),
                 ui::kTextPrimary);
        else if (gEdit.mode == ModeTriggers)
            line("Триггеров: " +
                     std::to_string(gEdit.doc.mission.triggers.size()) +
                     "  выбран: " + std::to_string(gEdit.selectedTrigger),
                 ui::kTextPrimary);
        line("F1 - все горячие клавиши", ui::kTextHint);
    } else if (gEdit.rightTab == RightTab::Layers) {
        line("СЛОИ", ui::kTextAccent);
        y += 2.0f;
        font.draw(ren, area.x + area.w - 60.0f, y, 1, "вид",
                  ui::kTextMuted);
        font.draw(ren, area.x + area.w - 32.0f, y, 1, "ред",
                  ui::kTextMuted);
        y += 16.0f;
        const bool visible[4] = {true, gEdit.showUnits,
                                 gEdit.showBuildings, gEdit.showZones};
        const bool locked[4] = {gEdit.lockTerrain, gEdit.lockUnits,
                                gEdit.lockBuildings, false};
        for (int row = 0; row < 4; ++row) {
            const float ry = area.y + 34.0f + float(row) * 20.0f;
            font.draw(ren, area.x + 8.0f, ry, 1, kLayerRows[row].name,
                      (row == 1 && locked[row]) ||
                              (row == 2 && locked[row])
                          ? ui::kErrorRed
                          : ui::kTextPrimary);
            SDL_FRect vis, lock;
            layerControlRects(area, row, vis, lock);
            if (kLayerRows[row].hasVisibility) {
                SDL_SetRenderDrawColor(ren, 44, 60, 80, 255);
                SDL_RenderFillRect(ren, &vis);
                SDL_SetRenderDrawColor(ren, 90, 110, 140, 255);
                SDL_RenderRect(ren, &vis);
                drawCenteredText(ren, font, vis,
                                 visible[row] ? "в" : "с",
                                 visible[row] ? ui::kTextHint
                                              : ui::kTextMuted);
            }
            if (kLayerRows[row].hasLock) {
                SDL_SetRenderDrawColor(ren, 44, 60, 80, 255);
                SDL_RenderFillRect(ren, &lock);
                SDL_SetRenderDrawColor(ren, 90, 110, 140, 255);
                SDL_RenderRect(ren, &lock);
                drawCenteredText(ren, font, lock,
                                 locked[row] ? "з" : "р",
                                 locked[row] ? ui::kErrorRed
                                             : ui::kTextPrimary);
            }
        }
        y = area.y + 34.0f + 4.0f * 20.0f + 8.0f;
        line("в/с - видимость, р/з - правка/замок", ui::kTextHint);
    }
}

int hitModeTab(float x, float y) {
    SDL_FRect tabs[kModeTabCount];
    modeTabRects(tabs);
    for (int i = 0; i < kModeTabCount; ++i)
        if (x >= tabs[i].x && x < tabs[i].x + tabs[i].w &&
            y >= tabs[i].y && y < tabs[i].y + tabs[i].h)
            return i;
    return -1;
}

int hitTopAction(float x, float y) {
    SDL_FRect buttons[kTopActionCount];
    topActionRects(buttons);
    for (int i = 0; i < kTopActionCount; ++i)
        if (x >= buttons[i].x && x < buttons[i].x + buttons[i].w &&
            y >= buttons[i].y && y < buttons[i].y + buttons[i].h)
            return i;
    return -1;
}

void refreshProblems(const br::Content& content) {
    gEdit.problems.clear();
    for (const ValidationIssue& issue : validateDocument(content, gEdit.doc)) {
        gEdit.problems.push_back(
            std::string(issue.error ? "ОШИБКА: " : "ЗАМЕЧАНИЕ: ") +
            issue.text);
    }
    if (gEdit.problems.empty()) gEdit.problems.push_back("Проблем не найдено.");
    gEdit.problemsOpen = true;
}

bool executeTopAction(TopAction action, FileOps& files,
                      const br::Content& content) {
    if (!topActionEnabled(action)) return false;
    switch (action) {
        case TopAction::Undo:
            if (gEdit.doc.undo()) gEdit.doc.status = "отменено";
            break;
        case TopAction::Redo:
            if (gEdit.doc.redo()) gEdit.doc.status = "повторено";
            break;
        case TopAction::Save:
            files.requestSave();
            break;
        case TopAction::Help:
            gEdit.helpOpen = true;
            gEdit.doc.status = "справка: F1 или Esc — закрыть";
            break;
        case TopAction::Problems:
            refreshProblems(content);
            gEdit.doc.status = "проблемы: F8 или Esc — закрыть";
            break;
        default:
            return false;
    }
    return true;
}

void drawTopBar(SDL_Renderer* ren, br::FontAtlas& font) {
    const SDL_FRect bar = topBarRect();
    SDL_SetRenderDrawColor(ren, 30, 34, 48, 255);
    SDL_RenderFillRect(ren, &bar);
    SDL_SetRenderDrawColor(ren, ui::kButtonBorder.r, ui::kButtonBorder.g,
                           ui::kButtonBorder.b, 255);
    SDL_RenderLine(ren, 0.0f, bar.h - 1.0f, bar.w, bar.h - 1.0f);

    SDL_FRect tabs[kModeTabCount];
    modeTabRects(tabs);
    for (int i = 0; i < kModeTabCount; ++i) {
        const bool active = int(gEdit.mode) == i;
        const bool hovered = i == gEdit.hoverModeTab;
        SDL_SetRenderDrawColor(ren, active ? 60u : (hovered ? 52u : 44u),
                               active ? 78u : (hovered ? 62u : 47u),
                               active ? 108u : (hovered ? 82u : 60u), 255);
        SDL_RenderFillRect(ren, &tabs[i]);
        SDL_SetRenderDrawColor(ren,
                               active ? ui::kButtonActiveBorder.r
                                      : ui::kButtonBorder.r,
                               active ? ui::kButtonActiveBorder.g
                                      : ui::kButtonBorder.g,
                               active ? ui::kButtonActiveBorder.b
                                      : ui::kButtonBorder.b,
                               255);
        SDL_RenderRect(ren, &tabs[i]);
        drawCenteredText(ren, font, tabs[i],
                         std::to_string(i + 1) + " " +
                             editorModeLabel(static_cast<EditorMode>(i)),
                         active ? ui::kTextPrimary : ui::kTextMuted);
    }

    SDL_FRect buttons[kTopActionCount];
    topActionRects(buttons);
    for (int i = 0; i < kTopActionCount; ++i) {
        const TopAction action = static_cast<TopAction>(i);
        const bool enabled = topActionEnabled(action);
        const bool hovered = i == gEdit.hoverTopAction;
        SDL_SetRenderDrawColor(ren, hovered ? 58 : 44, hovered ? 66 : 47,
                               hovered ? 88 : 60, 255);
        SDL_RenderFillRect(ren, &buttons[i]);
        SDL_SetRenderDrawColor(ren, hovered ? 150 : 90,
                               hovered ? 180 : 96, hovered ? 220 : 120, 255);
        SDL_RenderRect(ren, &buttons[i]);
        drawCenteredText(ren, font, buttons[i], actionLabel(action),
                         enabled ? ui::kTextPrimary : SDL_Color{110, 115, 130, 255});
    }

    const std::string layers =
        std::string("Слои: Р:") + (gEdit.lockTerrain ? "замок" : "ред") +
        "  Ю:" + (gEdit.showUnits ? "вид" : "скр") +
        (gEdit.lockUnits ? "+зам" : "") +
        "  Зд:" + (gEdit.showBuildings ? "вид" : "скр") +
        (gEdit.lockBuildings ? "+зам" : "") +
        "  Зн:" + (gEdit.showZones ? "вид" : "скр");
    font.draw(ren, 10.0f, 34.0f, 1, font.fitText(layers, 1000.0f, 1),
              ui::kTextMuted);
}

}  // namespace ed
