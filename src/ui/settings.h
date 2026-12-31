// ui/settings — настройки игры и экран настроек.
//
// Что настраивается: громкость музыки, громкость эффектов, скорость игры
// (50/100/200 %). Хранятся в settings.json рядом с исполняемым файлом.
//
// Экран: чёрный фон, жёлтый заголовок, строки «название — значение» с
// кнопками «<» и «>»; внизу кнопки «По умолчанию» и «Готово». Выбранная
// строка подсвечена (жёлтая плашка, чёрный текст). Управление:
// стрелки/WASD, Enter — готово, Esc — готово; мышь — наведение, клик по
// строке, по кнопкам «<»/«>», «По умолчанию» и «Готово».
//
// Зависимости: SDL3, render/font.h, render/audio.h, render/sound.h.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

#include "render/audio.h"
#include "render/font.h"
#include "render/sound.h"

namespace br {

// Настройки игры.
struct GameSettings {
    int musicVolume = 100;   // 0..100
    int soundVolume = 100;   // 0..100
    int gameSpeed = 100;     // 25..300 %; 100 % — прежние 50 % темпа
    int difficult = 0;       // 0 — норма, 1 — сложно (DIFFIC)
    int musicMode = 0;       // 0 — авто, 1 — вручную, 2 — выкл
    int musicTrack = 0;      // индекс трека для ручного режима
    bool musicAutoNext = false;  // автопереход к следующему треку
    bool musicShuffle = false;   // случайный трек
    bool musicLoop = true;       // автоповтор трека / плейлиста
    bool showUnitStanceBadges = true;        // значки режимов под юнитом
    bool showUnselectedStanceBadges = true;  // значки и у невыделенных
    // Дополнительный вертикальный сдвиг спрайтов юнитов, % размера клетки.
    // 0 — штатная привязка: обычные снизу, крупные (катапульты) по центру.
    int unitSpriteOffsetY = 0;               // -25..25, шаг 5
    bool fullscreen = false;     // полноэкранный режим
    int resolution = 2;          // 0:800x600, 1:1024x768, 2:1280x720, 3:1366x768, 4:1600x900, 5:1920x1080
    int uiScale = 100;           // масштаб интерфейса в % (75, 100, 125, 150)
    int mapZoom = 3;             // зум карты (1..4)
    // Туман войны: true — обычный (невидимое сейчас скрыто/затемнено),
    // false — разведанное навсегда видно, чёрные только неизвестные клетки.
    bool fogOfWar = true;

    // Поведение крестьян (отдельный пункт «Настройки поведения»).
    // 0 — автопоиск выкл, 1 — рядом (20/40), 2 — шире (40/60),
    // 3 — известные (60/80).
    int peasantMineSearch = 1;
    int peasantWaitTicks = 15;   // 15/30/60/100/200 (0.3/0.6/1.2/2/4 с)
    bool peasantPassWaiting = false;  // пропускать ожидающих союзников
    // Поведение магов: 0 — только поддержка, 1 — поддержка, иначе
    // магический выстрел, 2 — стражи поддерживают, атакующие стреляют.
    int mageBehavior = 1;

    // Групповые приказы игрока: разрешать обход стоящих союзников своей
    // группы, предельная длина обходного маршрута (клетки) и сколько
    // тиков ждать освобождения прохода до снятия приказа.
    bool groupAllowDetour = true;
    int groupMaxDetour = 12;
    int groupWaitTicks = 150;   // 100..250, шаг 25 (2..5 с при 50 Гц)
    // Поведение катапульты: 0 — безопасная позиция/стрельба рядом,
    // 1 — разрешить стрельбу по своим, 2 — не стрелять при своих в 3x3.
    int siegeBehavior = 0;
    int siegeRepositionLimit = 5;

    // Авто-преследование боевых юнитов игрока: если цель вне радиуса
    // оружия, а путь до позиции атаки длиннее лимита — не преследовать.
    bool attackerLimitAutoChase = true;
    int attackerAutoChaseLimit = 20;   // клетки, 5..60
    // Простаивающие боевые юниты игрока сами атакуют ближайшее вражеское
    // здание в радиусе скана, если рядом нет вражеских юнитов.
    bool autoAttackBuildings = true;

    // Автоповедение простаивающих крестьян игрока.
    bool peasantAutoRepair = false;
    int peasantRepairRadius = 10;      // клетки, 3..30
    bool peasantAutoWood = false;
    int peasantWoodRadius = 10;        // клетки, 3..30

    // Клавиши 6 слотов правой панели команд.
    std::array<std::string, 6> commandKeys{"R", "T", "Y", "U", "I", "O"};

    // Камера (вверх, вниз, влево, вправо) и скорость игры.
    std::array<std::string, 6> cameraKeys{"W", "S", "A", "D", "PageDown",
                                          "PageUp"};
    std::string mouseSelect = "LEFT";
    std::string mouseOrder = "RIGHT";
};

// Множитель темпа симуляции по проценту из настроек. Калибровка: то, что
// раньше было 50 %, теперь 100 % — поэтому делим на 200, а не на 100.
inline double gameSpeedFactor(int gameSpeed) {
    return double(gameSpeed) / 200.0;
}

// Прогресс кампании: максимальный открытый номер миссии для каждой расы.
struct CampaignProgress {
    int humanUnlocked = 1;
    int kungUnlocked = 1;
    std::string lastCampaign = "human";
    int lastLevel = 1;
};

// Прямоугольники строки настроек: сама строка, кнопки «<» и «>».
struct SettingsRowRect {
    SDL_FRect row;
    SDL_FRect slider;
    SDL_FRect minus;
    SDL_FRect plus;
};

// Раскладка строк (одна и та же для отрисовки и для мыши).
std::vector<SettingsRowRect> settingsLayout();

// Прямоугольник кнопки «Готово».
SDL_FRect settingsDoneRect();

// Прямоугольник кнопки «По умолчанию» (слева от «Готово»).
SDL_FRect settingsDefaultsRect();

// Читает settings.json. Нет файла/ошибка — значения по умолчанию.
//
// Вход: path; out — куда записать.
// Выход: пустая строка (ошибки не критичны и не сообщаются).
std::string loadSettings(const std::string& path, GameSettings& out);

// Записывает settings.json.
bool saveSettings(const std::string& path, const GameSettings& settings);

// Прогресс кампании (progress.json).
void loadProgress(const std::string& path, CampaignProgress& out);
bool saveProgress(const std::string& path, const CampaignProgress& progress);
// Засчитывает победу в JSON-миссии: открывает следующую и запоминает место.
// Вызывается общим обработчиком завершения сессии в main.cpp.
void applyCampaignWin(CampaignProgress& progress, const std::string& campaign,
                      int levelNumber);

// Применяет громкости к проигрывателям (nullptr допустим).
void applySettings(const GameSettings& settings, MusicPlayer* music,
                   SoundPlayer* sound);

// Применяет полноэкранный режим, разрешение окна и постоянный физический
// масштаб интерфейса (пересчитывает kWidth/kHeight под обзор карты).
//
// Логический размер рендерера = размер окна в пикселях / (DPI * uiScale),
// поэтому интерфейс и карта увеличиваются вместе с масштабом. Для
// корректного перевода координат мыши включается логическая презентация
// LETTERBOX (соотношение сторон сохраняется, так как kWidth/kHeight
// выводятся из того же окна).
//
// Вход: win, ren; settings; resizeWindow — менять ли размер окна под
//   выбранное разрешение (false при событии изменения размера окна).
void applyDisplaySettings(SDL_Window* win, SDL_Renderer* ren,
                          const GameSettings& settings,
                          bool resizeWindow = true);

// Рисует экран настроек (без цикла).
//
// Вход: ren; font; settings; sel — выбранная строка.
void drawSettings(SDL_Renderer* ren, br::FontAtlas& font,
                  const GameSettings& settings, int sel,
                  const std::vector<MusicTrackInfo>& tracks = {});

// Экран настроек: цикл до «Готово»/Esc.
//
// Вход: ren; font; settings (меняется на месте); music/sound — для
//   мгновенного применения громкости (nullptr допустим);
//   levelMusicId — поле music уровня (fsMUS): при переключении режима на
//   «Авто» сразу включается трек уровня (-1 — не переключать).
// Выход: true, если пользователь что-то изменил.
bool runSettings(SDL_Renderer* ren, br::FontAtlas& font, GameSettings& settings,
                 MusicPlayer* music, SoundPlayer* sound,
                 const std::vector<MusicTrackInfo>& tracks = {},
                 int levelMusicId = -1);

// Отдельный экран «Настройки поведения» (юниты, группы, катапульты). Возвращает true,
// если значения менялись; сохранение settings.json — на вызывающем.
bool runPeasantSettings(SDL_Renderer* ren, br::FontAtlas& font,
                        GameSettings& settings);

// Список мелодий плеера: выбор трека из полного списка tracks.json.
// Выход: true, если выбран новый трек или изменён режим.
bool runTrackSelect(SDL_Renderer* ren, br::FontAtlas& font,
                    GameSettings& settings, MusicPlayer* music,
                    const std::vector<MusicTrackInfo>& tracks);

// Экран переназначения 6 клавиш панели команд.
bool runCommandKeys(SDL_Renderer* ren, br::FontAtlas& font,
                    GameSettings& settings);

// Экран переназначения WASD/стрелок и кнопок мыши.
bool runControlKeys(SDL_Renderer* ren, br::FontAtlas& font,
                    GameSettings& settings);

}  // namespace br
