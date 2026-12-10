// core/key_config — конфигурация клавиш без зависимости ядра и UI от SDL.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace br {

// Одна команда и клавиши, которые её вызывают.
//
// Логика: список скан-кодов; проверка «нажата ли команда» идёт по массиву
// состояния клавиатуры или по скан-коду события.
struct KeyBinding {
    std::vector<int> keys;

    // Есть ли клавиша команды среди удерживаемых.
    //
    // Вход: state — массив SDL_GetKeyboardState.
    // Выход: true, если хотя бы одна клавиша нажата.
    bool anyDown(const bool* state) const;

    // Совпадает ли нажатая клавиша с командой.
    //
    // Вход: scancode — скан-код события клавиатуры.
    // Выход: true, если это клавиша команды.
    bool matches(int scancode) const;

    // Пустая ли команда (клавиши не заданы).
    bool empty() const { return keys.empty(); }
};

// Все настраиваемые команды игры.
struct KeyConfig {
    KeyBinding camUp;        // камера вверх
    KeyBinding camDown;      // камера вниз
    KeyBinding camLeft;      // камера влево
    KeyBinding camRight;     // камера вправо
    KeyBinding speedDown;    // скорость игры медленнее
    KeyBinding speedUp;      // скорость игры быстрее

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
    std::uint16_t groupModifier = 0x00c0u;

    // Кнопки мыши: выбор и приказ (1 — ЛКМ, 3 — ПКМ).
    std::uint8_t mouseSelect = 1u;
    std::uint8_t mouseOrder = 3u;
};

}  // namespace br
