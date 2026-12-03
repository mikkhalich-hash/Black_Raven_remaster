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

// Читает tasks.json.
//
// Вход: path; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
std::string loadTasks(const std::string& path, TaskTexts& out);

}  // namespace br
