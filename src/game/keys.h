// game/keys — загрузка и применение раскладки клавиш.
#pragma once

#include <cstdint>

#include "core/key_config.h"

namespace br {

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

// Применяет клавиши камеры, скорости игры и кнопки мыши из настроек.
void applyCustomControlKeys(KeyConfig& cfg,
                            const std::array<std::string, 6>& cameraKeys,
                            const std::string& mouseSelect,
                            const std::string& mouseOrder);

// Скрытый жест открытия отладочного экрана: пять одиночных нажатий
// клавиши debug_menu подряд, с паузой не более 2 секунд между соседними.
// Автоповтор удерживаемой клавиши не считается — его отсекает обработчик
// события (ev.key.repeat). После срабатывания счётчик сбрасывается.
struct DebugMenuGesture {
    int presses = 0;
    std::uint64_t lastMs = 0;

    bool press(std::uint64_t nowMs);
    void reset();
};

}  // namespace br
