// ui/hud — интерфейс: подсказка, панель отряда/здания, кнопки команд.
//
// Сюда вынесено всё, что рисует интерфейс поверх мира: drawHud (строка
// подсказки и сведения о юните), buildCommands (какие кнопки показывает
// панель при данном выделении), drawCommands (сетка кнопок поверх спрайта
// панели WBAR) и drawUi (панель отряда и здания внизу, правая колонка).
//
// Текстуры панели (panel.png из WBAR) и лист пиктограмм кнопок
// (WHUMBUTT/WORCBUTT) грузятся через loadHudTextures и освобождаются через
// destroyHudTextures, чтобы main.cpp не трогал их напрямую.
//
// Зависимости: game/selection.h (группы), core (content, rules, sim, tech),
// render (atlas, font, units).
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/content.h"
#include "core/fog.h"
#include "core/rules.h"
#include "core/sim.h"
#include "game/keys.h"
#include "render/atlas.h"
#include "render/font.h"
#include "game/state.h"
#include "ui/ui_config.h"
#include "render/units.h"

// Текстуры панели и листа пиктограмм (см. loadHudTextures).
extern SDL_Texture* gPanelTex;
extern SDL_Texture* gBtnSheet;
extern SDL_Texture* gResTilesTex;

// Экранный прямоугольник индикатора idx (0..5) нижней панели WBAR.
SDL_FRect wbarLedRect(int idx);

// Экранный прямоугольник плашки ресурсов; w<=0 — плашка выключена.
SDL_FRect resourcesBarRect();

// Геометрия правой колонки: панель масштабируется с сохранением пропорций
// и центрируется по вертикали у правого края окна.
struct PanelFrame {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float scale = 1.0f;
};

PanelFrame panelFrame();

// Игровая область без правой панели и нижней полосы HUD.
SDL_FRect gameViewportRect();

// Что делает кнопка панели команд.
enum class CmdKind {
    None = 0,
    Build = 1,
    Research = 2,
    Hire = 3,
    Move = 4,
    Harvest = 5,
    Repair = 6,
    BuildMenu = 7,
    HarvestMenu = 8,
    Back = 9,
    Cancel = 10,
    Attack = 11,
    Stop = 12,
    Shield = 13,
    Spell = 14,
    Info = 15,
    Page = 16,
    Path = 17,
    Wall = 18,
    Deliver = 19,
    DropCargo = 20,
    Hold = 21,     // «Держать»: удерживать позицию (UnitStance::Hold)
};

// Кнопка панели команд: что делает, иконка, цена.
struct CmdButton {
    CmdKind kind = CmdKind::None;
    int arg = 0;         // тип здания, номер ветки или тип юнита
    int tile = 0;        // тайл для иконки (0 — брать спрайт юнита)
    int unitType = -1;   // для найма: тип юнита (иконка из атласа)
    int owner = 0;       // чья иконка: палитра стороны (0..3)
    int icon = -1;       // пиктограмма из листа кнопок (row*16+col)
    int money = 0;
    int wood = 0;
    int researchLevel = 0;  // целевой уровень исследования (0 — следующий)
    int page = 0;           // для CmdKind::Page
    int infoKind = 0;       // для CmdKind::Info: 0 пища, 1 люди
    int queued = 0;         // для найма: сколько заказано (0..9)
    float progress = -1.0f; // прогресс текущего найма 0..1 (-1 — не идёт)
    bool enabled = true;
    bool active = false;    // режим активен у выделенных юнитов
    std::string name;
    std::string disabledReason;
    std::string hotkeyLabel;
};

// Ждёт ли кнопка клика по карте: её режим приказа уже выбран.
//
// Используется для подсветки «нажатой» кнопки, пока игрок выбирает цель
// (идти, атака, ремонт, дорога, частокол) или заклинание.
//
// Вход: button. Выход: true, если gApp.pending* соответствует этой кнопке.
bool commandAwaitsTarget(const CmdButton& button);

// Кнопки текущего кадра и их прямоугольники на экране (для попадания мыши).
extern std::vector<CmdButton> gCommands;
extern std::vector<SDL_FRect> gCommandRects;

// Грузит текстуры панели и листа пиктограмм.
//
// Вход: ren — рендерер.
// Выход: true, если панель загружена (пиктограммы могут не загрузиться —
// панель важнее).
bool loadHudTextures(SDL_Renderer* ren);

// Освобождает текстуры, загруженные loadHudTextures.
void destroyHudTextures();

// Рисует подсказку и сведения о выделенном юните.
//
// Вход: ren; font; sim; selection; catalog; rules; groupIndex — номер группы
// главного юнита (-1 — нет); playerSide.
void drawHud(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
             const std::vector<int>& selection, const br::UnitCatalog& catalog,
             const br::Rules& rules, int groupIndex, int playerSide,
             const std::string& hoverText = std::string());

// Собирает кнопки команд для текущего выделения.
//
// Вход: sim; content; selection; selectedBuilding; side — сторона игрока;
// fog — текущий туман (nullptr — считать все источники разведанными).
// Выход: до 6 кнопок в порядке показа.
std::vector<CmdButton> buildCommands(const br::SimState& sim,
                                     const br::Content& content,
                                     const std::vector<int>& selection,
                                     int selectedBuilding, int side,
                                     const br::FogState* fog = nullptr);

// Рисует сетку кнопок поверх спрайта панели и возвращает их прямоугольники.
//
// Учитывает обратную связь: наведение курсора (осветление фона и двойная
// золотистая рамка), удержание ЛКМ или активный режим приказа (иконка
// смещается вниз-вправо, подсвечивается тёплым оттенком, рамка ярче) и
// недоступность (рамка тусклая, иконка затемнена). Позиция курсора берётся
// из SDL_GetMouseState и переводится в координаты рендерера. Для кнопки под
// курсором (включая заблокированную) рисуется всплывающая подсказка с
// названием и ценой.
//
// Вход: ren; font; units; atlas; buttons; grid — сетка кнопок из ui.json;
// px0 — левый край панели; s — масштаб спрайта (kHeight / 192).
// Выход: прямоугольники кнопок (для попадания мыши).
std::vector<SDL_FRect> drawCommands(SDL_Renderer* ren, br::FontAtlas& font,
                                    br::UnitAtlas& units, br::TileAtlas& atlas,
                                    const std::vector<CmdButton>& buttons,
                                    const UiButtonGrid& grid, float px0,
                                    float py0, float s, int playerGold = 0,
                                    int playerWood = 0);

// Рисует панель отряда и здания внизу и правую колонку.
//
// Вход: ren; font; sim; selection; catalog; rules; units; selectedBuilding;
// contentRef — данные (здания, правила); tileAtlasRef — атлас тайлов для
// иконок кнопок; playerSide; fog — туман для блокировки неизвестных источников.
void drawUi(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
            const std::vector<int>& selection, const br::UnitCatalog& catalog,
            const br::Rules& rules, br::UnitAtlas& units, int selectedBuilding,
            const br::Content* contentRef, br::TileAtlas* tileAtlasRef,
            int playerSide, const br::FogState* fog = nullptr,
            const br::KeyConfig* keys = nullptr);

// Рисует баннер конца миссии (победа или поражение).
//
// Вход: ren; font; outcome — если None, ничего не рисуется.
void drawMissionBanner(SDL_Renderer* ren, br::FontAtlas& font,
                       br::MissionOutcome outcome);

// Рисует рамку выделения, если она активна (gApp.boxActive && boxDragging).
//
// Вход: ren.
void drawSelectionBox(SDL_Renderer* ren);

// Рисует окно задания/брифинга миссии в стиле оригинала.
//
// Вход: ren; font; lines — строки брифинга; title — название миссии;
//   levelLabel — строка уровня (например "Люди-1"); difficult — 0/1;
//   elapsedSeconds — время миссии в секундах.
void drawBriefing(SDL_Renderer* ren, br::FontAtlas& font,
                  const std::vector<std::string>& lines,
                  const std::string& title,
                  const std::string& levelLabel = std::string(),
                  int difficult = 0, int elapsedSeconds = 0,
                  const std::string& screenPath = std::string());

// Подбирает иллюстрацию брифинга по кампании и номеру уровня.
std::string briefingScreenFor(const std::string& campaign, int number);

// Прямоугольник и отрисовка кнопки «?» (Справка) на правой панели HUD.
SDL_FRect helpButtonRect();
void drawHelpButton(SDL_Renderer* ren, br::FontAtlas& font);

// Рисует оверлей справки по горячим клавишам (F1, без паузы симуляции).
void drawHelpOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                     const br::KeyConfig& keys);
