// ui/settings — настройки игры и экран настроек.
//
// Что настраивается: громкость музыки, громкость эффектов, скорость игры
// (50/100/200 %). Хранятся в settings.json рядом с исполняемым файлом.
//
// Экран: чёрный фон, жёлтый заголовок, строки «название — значение» с
// кнопками «<» и «>»; внизу кнопка «Готово». Выбранная строка подсвечена
// (жёлтая плашка, чёрный текст). Управление: стрелки/WASD, Enter — готово,
// Esc — готово; мышь — наведение, клик по строке, по кнопкам «<»/«>» и
// «Готово».
//
// Зависимости: SDL3, render/font.h, render/audio.h, render/sound.h.
#pragma once

#include <SDL3/SDL.h>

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
    int gameSpeed = 100;     // 50, 100, 200 (проценты)
};

// Прямоугольники строки настроек: сама строка, кнопки «<» и «>».
struct SettingsRowRect {
    SDL_FRect row;
    SDL_FRect minus;
    SDL_FRect plus;
};

// Раскладка строк (одна и та же для отрисовки и для мыши).
std::vector<SettingsRowRect> settingsLayout();

// Прямоугольник кнопки «Готово».
SDL_FRect settingsDoneRect();

// Читает settings.json. Нет файла/ошибка — значения по умолчанию.
//
// Вход: path; out — куда записать.
// Выход: пустая строка (ошибки не критичны и не сообщаются).
std::string loadSettings(const std::string& path, GameSettings& out);

// Записывает settings.json.
bool saveSettings(const std::string& path, const GameSettings& settings);

// Применяет громкости к проигрывателям (nullptr допустим).
void applySettings(const GameSettings& settings, MusicPlayer* music,
                   SoundPlayer* sound);

// Рисует экран настроек (без цикла).
//
// Вход: ren; font; settings; sel — выбранная строка.
void drawSettings(SDL_Renderer* ren, br::FontAtlas& font,
                  const GameSettings& settings, int sel);

// Экран настроек: цикл до «Готово»/Esc.
//
// Вход: ren; font; settings (меняется на месте); music/sound — для
//   мгновенного применения громкости (nullptr допустим).
// Выход: true, если пользователь что-то изменил.
bool runSettings(SDL_Renderer* ren, br::FontAtlas& font, GameSettings& settings,
                 MusicPlayer* music, SoundPlayer* sound);

}  // namespace br
