// core/mission — описание миссии во внешнем файле.
//
// Миссия хранит то, что раньше лежало только в секциях .brmap: сторону
// игрока, имя, брифинг, зоны и триггеры. Если для карты есть
// data/missions/<id>.json, он замещает секции карты; иначе миссия
// собирается из самой карты (обратная совместимость).
//
// Зависимости: core/json.h, core/map.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

#include "core/map.h"

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Описание миссии.
struct Mission {
    std::string id;        // идентификатор (совпадает с именем файла карты)
    std::string name;      // название миссии
    int human = 0;         // сторона игрока (0 — люди, 1 — кунги)
    std::string briefing;  // id текста задания (tasks.json), если есть
    std::vector<std::string> briefingLines;  // строки для показа
    std::vector<Zone> zones;
    std::vector<Trigger> triggers;
    // Откуда прочитана внешняя миссия. Пусто, если миссия встроена в карту.
    // Редактор пишет изменения именно в этот файл, иначе они были бы
    // перекрыты при следующем запуске игры (content.cpp).
    std::string sourcePath;
};

// Читает миссию из JSON.
//
// Вход: path — путь к файлу; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
[[nodiscard]] tl::expected<Mission, LoadError> loadMission(
    const std::string& path);

// Собирает миссию в JSON (для экспорта из карты).
//
// Вход: m.
// Выход: текст JSON.
std::string dumpMission(const Mission& m);

// Проверяет, что id миссии — одно безопасное имя файла (без разделителей
// пути, «..», диска и хвостовых точек/пробелов), а не путь.
bool isSafeMissionId(const std::string& id);

}  // namespace br
