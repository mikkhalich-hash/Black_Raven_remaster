// ui/ui_config — настройки интерфейса из assets/data/ui.json.
//
// Вынесены размер окна и заголовок, путь шрифта, геометрия правой панели
// (в координатах спрайта panel.png) и цвета. Код интерфейса читает gUi,
// а не литералы, поэтому панель можно двигать и перекрашивать без сборки.
//
// Зависимости: SDL3, core/json.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

#include "core/assets.h"

// Логический размер экрана интерфейса (обновляется при смене разрешения).
extern int kWidth;
extern int kHeight;

// Прямоугольник в координатах спрайта панели.
struct UiRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    int spriteDy = 0;   // сдвиг спрайта внутри рамки (в пикселях панели)
};

// Где рисовать иконки уровня юнита (в координатах панели).
struct UiLevelIcons {
    int x = 46;
    int y = 41;
    int size = 8;
    int gap = 2;
};

// Номера иконок в листе кнопок (assets/data/ui_buttons.json).
struct UiButtons {
    int move = 1;
    int cancel = 2;
    int noHarvest = 3;
    int shield = 4;
    int blade = 7;
    int bow = 10;
    int horse = 13;
    int harvestWood = 18;
    int harvestMine = 19;
    int build = 20;
    int buildExtra = 21;
    int repair = 44;
    int attack = 71;
    int spellCleric = 45;
    int spellWizard = 48;
    int infoPeople = 77;
    int infoFood = 78;
    int back = 2;
};

// Сетка кнопок: 2 столбца x 3 ряда, координаты в panel.png.
struct UiButtonGrid {
    std::array<int, 2> x{8, 32};
    std::array<int, 3> y{81, 105, 129};
    int size = 21;
};

// Параметры бейджа счётчика очереди на кнопке найма.
struct UiQueueBadge {
    int scale = 2;                     // масштаб шрифта (1 = 8x8, 2 = 16x16)
    int offsetX = 5;                   // отступ по горизонтали от угла кнопки, px
    int offsetY = 5;                   // отступ по вертикали от угла кнопки, px
    std::string align = "bottom_left"; // bottom_left, bottom_right, top_left, top_right
};

// Геометрия 6 индикаторов outLED в пикселях panel.png (62x192).
struct UiWbarLeds {
    int x = 1;
    int y = 160;
    int cellW = 15;
    int cellH = 15;
    int gapX = 1;
    int gapY = 1;
    int cols = 3;
    int rows = 2;
};

// Параметры блока золота и леса слева от правой панели (res_tiles.png).
struct UiResourcesBar {
    bool enabled = true;
    std::string sprite = "assets/sprites/ui/res_tiles.png";
    int srcSize = 16;
    int woodSrcX = 0;
    int goldSrcX = 16;
    int iconSize = 20;
    int offsetFromPanel = 8;
    int y = 8;
    int textScale = 2;
    bool padZeros = false;
};

// Геометрия правой панели (координаты внутри panel.png 62x192).
struct UiPanel {
    std::string sprite = "assets/sprites/ui/panel.png";
    std::string buttonsSheet = "assets/sprites/ui/btns_hum.png";
    int spriteWidth = 62;
    int spriteHeight = 192;
    int buttonSprite = 24;     // размер иконки в листе кнопок
    int buttonColumns = 10;    // столбцов в листе кнопок
    UiButtonGrid unitButtons;      // меню юнита (крестьянин и т.п.)
    UiButtonGrid buildingButtons;  // меню здания (найм, исследования)
    UiQueueBadge queueBadge;       // счётчик очереди на кнопке найма
    UiWbarLeds wbarLeds;           // 6 индикаторов outLED внизу панели
    UiResourcesBar resourcesBar;   // блок золота и леса слева от панели
    UiRect portrait{6, 62, 37, 46};
    UiRect healthBar{35, 41, 4, 18};
    UiRect manaBar{40, 41, 4, 18};
    std::array<int, 2> goldText{34, 15};
    std::array<int, 2> woodText{34, 31};
    std::array<int, 2> nameText{3, 64};
    UiLevelIcons levelIcons;
};

// Геометрия нижней полосы (отряд и сведения о здании).
struct UiBottom {
    int height = 64;
    int squadX = 8;
    int squadY = 4;
    int squadSize = 28;
    int squadGap = 6;
    int hpY = 34;
    int hpH = 4;
    int textX = 10;
    float buildingX = 0.45f;   // доля ширины окна
    // Полоса очереди производства: x — доля ширины окна, остальное в
    // логических пикселях. Иконки рисуются справа от сведений о здании.
    float queueX = 0.62f;
    int queueY = 10;
    int queueSize = 40;
    int queueGap = 4;
};

// Цвета интерфейса.
struct UiColors {
    SDL_Color gold{255, 240, 120, 255};
    SDL_Color wood{200, 255, 140, 255};
    SDL_Color health{220, 60, 60, 255};
    SDL_Color mana{90, 220, 240, 255};
};

// Настройки камеры (PC-управление): прокрутка у края экрана и мышь.
struct UiCamera {
    bool edgeScroll = true;     // прокрутка при подведении курсора к краю
    int edgeMargin = 14;        // ширина зоны у края, px
    float edgeSpeed = 10.0f;    // скорость прокрутки у края, px мира за кадр
    int panButton = 2;          // SDL_BUTTON_MIDDLE (2) — панорамирование
    int zoomMin = 1;
    int zoomMax = 4;
    float zoomStep = 1.0f;      // шаг колеса (в единицах зума)
};

// Раскладка миникарты. Не хардкодится в рендере: положение, размер и
// привязка берутся из ui.json, поэтому миникарту можно двигать без сборки.
struct MinimapLayoutConfig {
    bool enabled = true;
    std::string anchor = "bottom_left";  // top/bottom + left/right
    int x = 8;          // отступ от края, к которому привязана
    int y = 72;
    int width = 192;
    int height = 192;
    int borderThickness = 2;
    int opacity = 220;  // 0..255
    bool showFog = true;
    bool showBuildings = true;

    // Прямоугольник на экране для окна заданного размера.
    SDL_FRect rectFor(int windowWidth, int windowHeight) const;
};

// Пути к заставкам и экранам кампании (assets/data/ui.json, блок "screens").
struct UiSplashItem {
    std::string image;
    int durationMs = 2400;
};

struct UiScreens {
    std::string dir = "assets/art/screens";
    std::vector<UiSplashItem> startup = {{"CROW1.png", 2400}};
    std::string defeat = "W_END2.png";
    std::string victoryHuman = "W_END_H.png";
    std::string victoryKung = "W_END_K.png";

    std::vector<std::string> briefingHuman = {
        "CASTLE.png",   "WARRIOR.png", "ARCER.png",   "O_HOLYPL.png",
        "SPIDER.png",   "SWORD.png",   "HORSE.png",   "KNIGHTS.png",
        "TWOTOWER.png", "DRAGON1.png", "MAP.png",     "PRINCE.png",
        "CHESS.png",    "HELLFIRE.png","LADY.png",    "TZAR.png"};
    std::vector<std::string> briefingKung = {
        "GIRL.png",     "MONGOL.png",  "SEKIRA.png",  "IDOL.png",
        "O_SHIELD.png", "DRAGHEAD.png","HORSE.png",   "GIGANT.png",
        "TWOTOWER.png", "SCULL.png",   "SATAN.png",   "MORTE.png",
        "OLD_MAN.png",  "HELLFIRE.png","DRAGON1.png", "CASTLE.png"};

    std::string resolve(const std::string& file) const {
        if (file.empty() || dir.empty()) return file;
        if (file.front() == '/' || file.front() == '\\' ||
            file.find(':') != std::string::npos ||
            file.rfind("assets/", 0) == 0 || file.rfind("assets\\", 0) == 0)
            return file;
        if (dir.back() == '/' || dir.back() == '\\') return dir + file;
        return dir + "/" + file;
    }
};

// Все настройки интерфейса.
struct UiConfig {
    int windowWidth = 1280;
    int windowHeight = 720;
    std::string title = "Чёрный Ворон — brgame";
    std::string fontPath = "assets/data/wfont.png";
    UiPanel panel;
    UiBottom bottom;
    UiColors colors;
    UiButtons buttons;
    UiCamera camera;
    MinimapLayoutConfig minimap;
    UiScreens screens;
};

// Глобальные настройки интерфейса (заполняются один раз при запуске).
extern UiConfig gUi;

// Читает ui.json.
//
// Вход: path — путь к файлу; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
std::string loadUi(const std::string& path, UiConfig& out,
                   const br::AssetManifest* manifest = nullptr);

// Читает ui_buttons.json (номера иконок кнопок).
//
// Вход: path; out — куда записать (значения по умолчанию при ошибке).
// Выход: пустая строка при успехе; иначе текст ошибки.
std::string loadButtons(const std::string& path, UiButtons& out);
