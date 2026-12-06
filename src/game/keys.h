// game/keys — настройка клавиш из файла.
//
// Клавиши вынесены из кода в assets/data/keys.json, чтобы их можно было
// менять без пересборки: у каждой команды список имён клавиш SDL
// (например, "W", "LEFT", "KP_PLUS"). Используются скан-коды, поэтому
// раскладка клавиатуры не важна: "W" — это физическая клавиша.
//
// Если файла нет или он битый, игра работает на встроенных значениях по
// умолчанию и сообщает об этом одной строкой в консоль.
//
// Зависимости: SDL3, core/json.h, <string>, <vector>.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <string>
#include <vector>

namespace br {

// Одна команда и клавиши, которые её вызывают.
//
// Логика: список скан-кодов; проверка «нажата ли команда» идёт по массиву
// состояния клавиатуры или по скан-коду события.
struct KeyBinding {
    std::vector<SDL_Scancode> keys;

    // Есть ли клавиша команды среди удерживаемых.
    //
    // Вход: state — массив SDL_GetKeyboardState.
    // Выход: true, если хотя бы одна клавиша нажата.
    bool anyDown(const bool* state) const;

    // Совпадает ли нажатая клавиша с командой.
    //
    // Вход: scancode — скан-код события клавиатуры.
    // Выход: true, если это клавиша команды.
    bool matches(SDL_Scancode scancode) const;

    // Пустая ли команда (клавиши не заданы).
    bool empty() const { return keys.empty(); }
};

// Все настраиваемые команды игры.
struct KeyConfig {
    KeyBinding camUp;        // камера вверх
    KeyBinding camDown;      // камера вниз
    KeyBinding camLeft;      // камера влево
    KeyBinding camRight;     // камера вправо

    KeyBinding quit;         // выход из игры
    KeyBinding stop;         // остановить выделенных
    KeyBinding harvestWood;  // рубить лес
    KeyBinding harvestMine;  // работать на шахте
    KeyBinding zoomIn;       // приблизить
    KeyBinding zoomOut;      // отдалить
    KeyBinding nextTrack;    // следующий трек
    KeyBinding musicStop;    // остановить музыку
    KeyBinding build;        // построить здание под курсором
    KeyBinding research;     // начать первое доступное исследование
    KeyBinding researchScreen;  // открыть экран исследований
    KeyBinding debugMenu;       // отладочный экран
    KeyBinding help;            // справка по горячим клавишам (F1)
    KeyBinding briefing;        // окно задания миссии (F2)
    KeyBinding saveGame;        // быстрое сохранение
    KeyBinding loadGame;        // быстрая загрузка

    // Группы отрядов 1..9, 0 (10 слотов): цифра выбирает, с модификатором — назначает.
    KeyBinding groupSlots[10];

    // Слоты 1..6 правой панели команд (R, T, Y, U, I, O).
    KeyBinding commandSlots[6];

    // Модификатор назначения группы (по умолчанию Ctrl).
    SDL_Keymod groupModifier = SDL_KMOD_CTRL;

    // Кнопки мыши: выбор и приказ (по умолчанию ЛКМ/ПКМ).
    Uint8 mouseSelect = SDL_BUTTON_LEFT;
    Uint8 mouseOrder = SDL_BUTTON_RIGHT;
};

// Загружает настройки клавиш.
//
// Логика:
//   1. Файл разбирается общим JSON-парсером.
//   2. Каждое имя клавиши переводится в скан-код (SDL_GetScancodeFromName).
//   3. Неизвестные имена попадают в список предупреждений, но не мешают
//      загрузке: команда просто остаётся без этой клавиши.
//
// Вход: path — путь к keys.json; out — куда записать; warnings — куда
//   добавить замечания (может быть nullptr).
// Выход: пустая строка при успехе; иначе текст ошибки (файл не прочитан
//   или нет блока bindings). Встроенные значения при этом не меняются.
std::string loadKeys(const std::string& path, KeyConfig& out,
                     std::vector<std::string>* warnings);

// Значения по умолчанию — те же, что в assets/data/keys.json.
//
// Вход: нет. Выход: заполненная конфигурация.
KeyConfig defaultKeys();

// Применяет пользовательские клавиши 6 слотов панели из настроек.
void applyCustomCommandKeys(KeyConfig& cfg,
                            const std::array<std::string, 6>& keyNames);

// Применяет клавиши камеры (WASD) и кнопки мыши из настроек.
void applyCustomControlKeys(KeyConfig& cfg,
                            const std::array<std::string, 4>& cameraKeys,
                            const std::string& mouseSelect,
                            const std::string& mouseOrder);

}  // namespace br
