// ui/hud — интерфейс: подсказка, панель отряда/здания, кнопки команд.
//
// Сюда вынесено всё, что рисует интерфейс поверх мира: drawHud (строка
// подсказки и сведения о юните), buildCommands (какие кнопки показывает
// панель при данном выделении), drawCommands (сетка кнопок поверх спрайта
// панели WBAR) и drawUi (панель отряда и здания внизу, правая колонка).
//
// Текстуры панели (panel.png из WBAR) и лист пиктограмм кнопок
// (WHUMBUTT/WORCBUTT) грузятся через loadHudTextures и освобождаются через
// destroyHudTextures; владелец — HudState в SdlRuntime.
//
// Зависимости: core (content, rules, sim, tech), render (atlas, font, units),
// ui/ui_config.h.
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "core/content.h"
#include "core/fog.h"
#include "core/rules.h"
#include "core/sim.h"
#include "core/key_config.h"
#include "render/atlas.h"
#include "render/font.h"
#include "ui/ui_config.h"
#include "render/units.h"

// Состояние HUD: текстуры панели, кнопки текущего кадра и их прямоугольники.

// Контекст экрана и состояния выбора для слоя UI (без привязки к game/).
struct UiContext {
    int viewW = 1280;
    int viewH = 720;
    int cmdPage = 0;
    int pendingOrder = 0;
    bool pendingPath = false;
    bool pendingWall = false;
    int pendingSpell = -1;
    int squadScroll = 0;
    bool boxActive = false;
    bool boxDragging = false;
    float boxX0 = 0.0f;
    float boxY0 = 0.0f;
    float boxX1 = 0.0f;
    float boxY1 = 0.0f;
    // Индекс контрольной группы (0..9) по id юнита, либо -1.
    const std::vector<int>* unitGroupIndex = nullptr;
};

// Видимая часть панели отряда в нижней полосе.
struct SquadView {
    int capacity = 1;       // сколько живых иконок помещается по ширине
    int liveCount = 0;      // сколько живых юнитов в выделении
    int scroll = 0;         // зажатое смещение среди живых юнитов
    int visibleCount = 0;   // сколько иконок показано
    std::vector<int> ids;   // id видимых иконок слева направо
};

// Считает видимое окно панели отряда. Отрисовка (drawUi) и обработка
// клика (session_mouse) обязаны использовать одну и ту же функцию, иначе
// клик попадает в соседнюю иконку или в пустое место.
//
// Вход: sim; selection; viewW — ширина логического экрана; scroll —
//   запрошенное смещение среди живых юнитов (зажимается в допустимые
//   границы). Выход: заполненный SquadView.
SquadView squadView(const br::SimState& sim, const std::vector<int>& selection,
                    int viewW, int scroll);

// Экранный прямоугольник индикатора idx (0..5) нижней панели WBAR.
SDL_FRect wbarLedRect(int idx, int viewW, int viewH);

// Геометрия правой колонки: панель масштабируется с сохранением пропорций
// и центрируется по вертикали у правого края окна.
struct PanelFrame {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float scale = 1.0f;
};

PanelFrame panelFrame(int viewW, int viewH);

// Игровая область без правой панели и нижней полосы HUD.
SDL_FRect gameViewportRect(int viewW, int viewH);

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
    Guard = 22,    // «Охранять»: атаковать подходящих и возвращаться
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
    int queued = 0;         // для найма: сколько заказано (0..99)
    float progress = -1.0f; // прогресс текущего найма 0..1 (-1 — не идёт)
    bool enabled = true;
    bool active = false;    // режим активен у выделенных юнитов
    std::string name;
    std::string disabledReason;
    std::string hotkeyLabel;
    std::string costText;   // цена маны заклинания для подсказки
    std::string hintText;   // дополнительная подсказка (двойной щелчок)
    std::string damageText; // урон атаки (диапазон по выделенным)
};

// Ждёт ли кнопка клика по карте: её режим приказа уже выбран.
//
// Используется для подсветки «нажатой» кнопки, пока игрок выбирает цель
// (идти, атака, ремонт, дорога, частокол) или заклинание.
//
// Вход: button. Выход: true, если ctx.pending* соответствует этой кнопке.
bool commandAwaitsTarget(const CmdButton& button,
                         const UiContext& ctx = UiContext{});

// Кнопка управления ожидающим заказом в полосе очереди.
struct QueueActionRect {
    SDL_FRect rect{0.0f, 0.0f, 0.0f, 0.0f};
    int waitIndex = -1;   // индекс в BuildingState::queue
    int action = 0;       // 0 — в начало, 1 — в конец, 2 — удалить
    bool enabled = true;  // ложь — кнопка показана, но действие недоступно
};

struct HudState {
    SDL_Texture* panelTex = nullptr;
    SDL_Texture* btnSheet = nullptr;
    SDL_Texture* btnSheetOrc = nullptr;
    SDL_Texture* resTilesTex = nullptr;
    std::vector<CmdButton> commands;
    std::vector<SDL_FRect> commandRects;
    SDL_FRect resourcesBarRect{0.0f, 0.0f, 0.0f, 0.0f};
    // Полоса очереди выбранного здания. queueRects/queueRectIndexes — только
    // ожидающие заказы (не текущий produceType), для наведения и кликов.
    std::vector<SDL_FRect> queueRects;
    std::vector<int> queueRectIndexes;
    std::vector<QueueActionRect> queueActionRects;
    SDL_FRect queueStripRect{0.0f, 0.0f, 0.0f, 0.0f};
    int queueBuildingId = -1;
    int queueScroll = 0;
    int queuePage = 1;
    int queueHoverIndex = -1;
    // Выбранный ЛКМ ожидающий заказ. Индекс действителен только для
    // queueBuildingId и снимка очереди queueSelectionSnapshot.
    int queueSelectedIndex = -1;
    int queueSelectedType = -1;
    std::vector<int> queueSelectionSnapshot;
};

// Экранный прямоугольник плашки ресурсов; w<=0 — плашка выключена.
SDL_FRect resourcesBarRect(const HudState& hud);

// Грузит текстуры панели и листа пиктограмм.
//
// Вход: ren — рендерер.
// Выход: true, если панель загружена (пиктограммы могут не загрузиться —
// панель важнее).
bool loadHudTextures(SDL_Renderer* ren, HudState& hud);

// Освобождает текстуры, загруженные loadHudTextures.
void destroyHudTextures(HudState& hud);

// Рисует подсказку и сведения о выделенном юните.
//
// Вход: ren; font; sim; selection; catalog; rules; groupIndex — номер группы
// главного юнита (-1 — нет); playerSide.
// hudHealthManaText: строка «здоровье X/Y, мана A/B» (без маны — 0/0).
std::string hudHealthManaText(const br::UnitState& u,
                              const br::UnitStats* stats, int maxMana);

void drawHud(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
             const std::vector<int>& selection, const br::UnitCatalog& catalog,
             const br::Rules& rules, int groupIndex, int playerSide,
             const std::string& hoverText = std::string(), int maxMana = 240);

// Собирает кнопки команд для текущего выделения.
//
// Вход: sim; content; selection; selectedBuilding; side — сторона игрока;
// fog — текущий туман (nullptr — считать все источники разведанными).
// Выход: до 6 кнопок в порядке показа.
std::vector<CmdButton> buildCommands(const br::SimState& sim,
                                     const br::Content& content,
                                     const std::vector<int>& selection,
                                     int selectedBuilding, int side,
                                     const br::FogState* fog = nullptr,
                                     const UiContext& ctx = UiContext{});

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
                                    float py0, float s, int playerGold,
                                    int playerWood, HudState& hud,
                                    const UiContext& ctx = UiContext{},
                                    const br::KeyConfig* keys = nullptr);

// Рисует панель отряда и здания внизу и правую колонку.
//
// Вход: ren; font; sim; selection; catalog; rules; units; selectedBuilding;
// contentRef — данные (здания, правила); tileAtlasRef — атлас тайлов для
// иконок кнопок; playerSide; fog — туман для блокировки неизвестных источников.
void drawUi(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
            const std::vector<int>& selection, const br::UnitCatalog& catalog,
            const br::Rules& rules, br::UnitAtlas& units, int selectedBuilding,
            const br::Content* contentRef, br::TileAtlas* tileAtlasRef,
            int playerSide, HudState& hud,
            const br::FogState* fog = nullptr,
            const br::KeyConfig* keys = nullptr,
            const UiContext& ctx = UiContext{});

// Рисует баннер конца миссии (победа или поражение).
//
// Вход: ren; font; outcome — если None, ничего не рисуется.
void drawMissionBanner(SDL_Renderer* ren, br::FontAtlas& font,
                       br::MissionOutcome outcome,
                       int viewW = 1280, int viewH = 720);

// Рисует рамку выделения, если она активна (ctx.boxActive && boxDragging).
//
// Вход: ren.
void drawSelectionBox(SDL_Renderer* ren,
                      const UiContext& ctx = UiContext{});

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
                  const std::string& screenPath = std::string(),
                  float scrollY = 0.0f, float* outMaxScroll = nullptr,
                  int viewW = 1280, int viewH = 720);

// Подбирает иллюстрацию брифинга по кампании и номеру уровня.
std::string briefingScreenFor(const std::string& campaign, int number);

// Прямоугольник и отрисовка кнопки «?» (Справка) на правой панели HUD.
SDL_FRect helpButtonRect(int viewW, int viewH);
void drawHelpButton(SDL_Renderer* ren, br::FontAtlas& font,
                    int viewW, int viewH);

// Рисует оверлей справки по горячим клавишам (F1, без паузы симуляции).
void drawHelpOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                     const br::KeyConfig& keys,
                     int viewW = 1280, int viewH = 720);
