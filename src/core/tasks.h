// core/tasks — тексты заданий/брифингов (tasks/tasks.json).
//
// Миссия ссылается на текст по id (например, "W101"), а сами строки лежат
// в tasks.json: id, заранее разбитые строки для показа и цельный текст.
//
// Зависимости: core/json.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Один текст задания.
struct TaskText {
    std::string id;                 // "W000", "W101", ...
    std::vector<std::string> lines;  // заранее разбитые строки
    std::string text;               // весь текст одной строкой
};

// Все тексты заданий.
struct TaskTexts {
    std::vector<TaskText> items;

    // Ищет текст по id.
    //
    // Вход: id. Выход: указатель или nullptr.
    const TaskText* find(const std::string& id) const;
};

// Читает tasks.json, возвращая типизированный результат.
//
// Ошибки: NotFound/ParseError — см. loadJsonFile; InvalidData — корень
// не массив (field = "tasks").
[[nodiscard]] tl::expected<TaskTexts, LoadError> loadTasks(
    const std::string& path);

// Устаревшая обёртка. Удалить после перевода всех вызывающих.
std::string loadTasks(const std::string& path, TaskTexts& out);

}  // namespace br
