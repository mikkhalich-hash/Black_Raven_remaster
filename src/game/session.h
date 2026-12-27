// game/session — интерактивная сессия игры: главный цикл.
//
// Инкапсулирует цикл while(running): обработку событий (handleEvent),
// движение камеры и шаг симуляции (update), отрисовку сцены и интерфейса
// (render). Все зависимости передаются в конструктор по ссылке — сессия
// не владеет атласами, симуляцией и данными, а только управляет кадром.
// Состояние UI и выделения хранится в AppState (поле app_); глобального
// синглтона состояния интерфейса больше нет.
//
// Зависимости: game/camera.h, game/selection.h, game/keys.h, game/cli_options.h,
// ui/hud.h, render/world_view.h, core/*.
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/content.h"
#include "core/fog.h"
#include "core/rules.h"
#include "core/sim.h"
#include "game/camera.h"
#include "game/cli_options.h"
#include "game/keys.h"
#include "game/state.h"
#include "render/audio.h"
#include "render/atlas.h"
#include "render/corpses.h"
#include "render/font.h"
#include "render/sound.h"
#include "render/units.h"
#include "render/world_view.h"
#include "ui/hud.h"
#include "ui/menu.h"
#include "ui/settings.h"

class GameSession {
public:
    GameSession(SDL_Renderer* ren, br::TileAtlas& atlas, br::UnitAtlas& unitAtlas,
                br::CorpseAtlas& corpses, bool corpseOk,
                br::EffectAtlas& effectAtlas, br::FontAtlas& hudFont,
                bool hudFontOk, br::SimState& sim, br::Content& content,
                br::MapData& map, br::Rules& rules, br::UnitCatalog& catalog,
                Camera& cam, br::FogState& fog, BuildPreview& buildPreview,
                br::MusicPlayer& music, std::vector<std::string>& trackFiles,
                int& trackIndex,
                const std::vector<br::MusicTrackInfo>& trackCatalog,
                int playerSide, int enemySide,
                br::GameSettings& settings, LaunchOptions& opts,
                HudState& hud, AppState initialApp = AppState{});

    AppState& appState() { return app_; }
    const AppState& appState() const { return app_; }

    // Запускает главный цикл. Выход: 0 (обычное завершение).
    int run();

    // Собирает контекст интерфейса из текущего состояния игры.
    UiContext buildUiContext() const;

    // Обрабатывает одно событие; при выходе ставит running = false.
    void handleEvent(const SDL_Event& rawEv, bool& running);

    // Открыт ли оверлей справки по горячим клавишам (F1 / кнопка «?»).
    bool helpVisible() const { return helpVisible_; }

    // Открыто ли окно целей миссии (старт миссии / F2).
    bool briefingVisible() const { return briefingVisible_; }

private:
    // Разбор событий по типам.
    void handleMouseDown(const SDL_Event& ev);
    void handleMouseUp(const SDL_Event& ev);
    void handleKeyDown(const SDL_Event& ev, bool& running);
    void openDebugMenu(bool& running);

    // Быстрое сохранение/загрузка (F5/F6 и меню паузы).
    void quickSave();
    void quickLoad();
    void saveToSlotMenu();
    void loadFromSlotMenu();
    void applyLoadedState(const std::string& oldTileset,
                          const std::string& label);

    // Индекс трека в trackFiles_ для значения fsMUS уровня.
    int resolveAutoTrackIndex(int fsMus) const;

    // Выполняет действие кнопки панели команд (клик или горячая клавиша).
    bool executeCommandButton(const CmdButton& cb);

    // Снимает MoveOnly с покинутых выделением юнитов по прибытии.
    void releaseUnselectedMoveOnly();

    // Можно ли отдавать приказы (миссия ещё идёт).
    bool ordersAllowed() const {
        return sim_.outcome == br::MissionOutcome::None;
    }

    // Движение камеры удерживаемыми клавишами и шаг симуляции.
    void update();

    // Пересчёт тумана и применение выбранного режима видимости.
    void refreshFog_();
    void applyFogMode_();

    // Отрисовка сцены, интерфейса, предпросмотра и рамки.
    void render();

    // Обновляет контекстный курсор по приказу и объекту под мышью.
    void updateCursor();

    // Объект под курсором мыши (для подсветки рамки и строки статуса).
    struct HoverTarget {
        bool valid = false;
        int cellX = -1;          // клетка под курсором
        int cellY = -1;
        int targetCx = -1;       // центр объекта (для здания 2x2/3x3 или клетки юнита)
        int targetCy = -1;
        int size = 1;            // 1 для юнита/клетки, 2 или 3 для здания
        int unitId = -1;         // id юнита или -1
        int buildingId = -1;     // id здания или -1
        int corpseId = -1;       // id трупа или -1
        int owner = -1;          // владелец объекта (0, 1, 2)
        bool isMine = false;     // true, если это рудник
        std::string label;       // готовая строка для drawHud
    };

    // Определяет объект под курсором с учётом тумана войны и границ HUD.
    HoverTarget findHoverTargetAt(float mx, float my) const;
    HoverTarget findHoverTarget() const;
    bool cursorRenderPos(float& mx, float& my) const;

    SDL_Renderer* ren_;
    br::TileAtlas& atlas_;
    br::UnitAtlas& unitAtlas_;
    br::CorpseAtlas& corpses_;
    br::EffectAtlas& effectAtlas_;
    bool corpseOk_;
    br::FontAtlas& hudFont_;
    bool hudFontOk_;
    br::SimState& sim_;
    br::Content& content_;
    br::MapData& map_;
    br::Rules& rules_;
    br::UnitCatalog& catalog_;
    Camera& cam_;
    br::FogState& fog_;
    BuildPreview& buildPreview_;
    br::MusicPlayer& music_;
    br::SoundPlayer sound_;
    std::vector<std::string>& trackFiles_;
    int& trackIndex_;
    std::vector<br::MusicTrackInfo> trackCatalog_;
    int playerSide_;
    int enemySide_;
    LaunchOptions& opts_;
    HudState& hud_;
    AppState app_;
    mutable std::vector<int> unitGroupIndex_;

    // Меню паузы: Esc открывает/закрывает, игра замирает.
    br::PauseMenu pauseMenu_;
    br::EndMenu endMenu_;        // экран конца миссии
    bool restartRequested_ = false;   // начать заново
    bool nextMissionRequested_ = false; // перейти к следующей миссии
    bool endShown_ = false;           // экран итога уже показан
    // Победа в 16-й миссии: обычный экран итога не нужен, сессия
    // завершается сразу, чтобы main запустил финальные титры.
    bool finalVictoryRequested_ = false;
    br::GameSettings& settings_;   // громкости и скорость игры
    bool exitToMenu_ = false;   // выход в главное меню, а не из игры

    // Экран брифинга показывается до первого нажатия.
    bool briefingVisible_ = false;
    float briefingScrollY_ = 0.0f;
    float briefingMaxScroll_ = 0.0f;
    // Оверлей справки по горячим клавишам (F1, не ставит игру на паузу).
    bool helpVisible_ = false;
    br::KeyConfig keyCfg_ = br::defaultKeys();
    double accumulator_ = 0.0;
    std::uint64_t lastCounter_ = 0;
    double kFreq_ = 0.0;
    std::uint64_t frames_ = 0;

    // Панорамирование средней кнопкой мыши (PC-управление).
    bool panning_ = false;
    float panLastX_ = 0.0f;
    float panLastY_ = 0.0f;

    // Протяжка по миникарте: тянем камеру за собой.
    bool minimapDrag_ = false;

    // Туман как слой/правила включён (--no-fog отключает его целиком).
    // Обычный или «только разведанное» режим задаёт settings_.fogOfWar.
    bool fogEnabled_ = true;

    // Отслеживание двойного клика ЛКМ по юниту.
    int lastClickUnitId_ = -1;
    std::uint64_t lastClickUnitTimeMs_ = 0;
    // После закрытия оверлея кнопкой мыши её парный MOUSE_BUTTON_UP не
    // должен попасть в игровой мир (снять выделение/выбрать объект).
    bool suppressMouseUntilRelease_ = false;

    // Двойное нажатие цифры группы (1..9, 0) для центрирования камеры.
    std::uint64_t lastGroupKeyTimeMs_ = 0;
    int lastGroupKeyIndex_ = -1;
    // Двойное нажатие клавиши слота команды заклинания (автоподдержка).
    std::uint64_t lastCommandKeyTimeMs_ = 0;
    int lastCommandKeyIndex_ = -1;
    // Скрытый жест: 5 нажатий debug_menu подряд (не чаще паузы 2 с).
    br::DebugMenuGesture debugMenuGesture_;

    // Номер контрольной группы по id юнита (0 — не в группе). Считается
    // перед отрисовкой, чтобы слой render не зависел от game/selection.
    std::vector<int> groupBadges_;

    // Временное экранное уведомление в HUD (трек, F5/F6).
    std::string statusBannerText_;
    SDL_Color statusBannerColor_{255, 235, 130, 255};
    std::uint64_t statusBannerUntilMs_ = 0;
    bool statusBannerRight_ = false;
    void showStatusBanner(const std::string& text, SDL_Color color,
                          Uint64 durationMs = 2500, bool right = false);

    // Зум карты: с уведомлением справа о новом значении.
    void applyZoom(int zoom);
    void applyZoomAt(int zoom, float screenX, float screenY);
};
