// core/tasks — тексты заданий: реализация.
//
// Подробное описание — в core/tasks.h.
//
// Зависимости: core/json.h, core/load_util.h.
#include "core/tasks.h"

#include "core/json.h"
#include "core/load_util.h"

namespace br {

const TaskText* TaskTexts::find(const std::string& id) const {
    for (const TaskText& t : items)
        if (t.id == id) return &t;
    return nullptr;
}

tl::expected<TaskTexts, LoadError> loadTasks(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    if (!root.isArray()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "tasks",
                                        "ожидался массив заданий"});
    }

    TaskTexts out;
    for (const json::Value& item : root.items()) {
        TaskText t;
        if (const json::Value* v = item.find("id")) t.id = v->asString();
        if (const json::Value* v = item.find("text")) t.text = v->asString();
        if (const json::Value* lines = item.find("lines")) {
            if (lines->isArray())
                for (const json::Value& l : lines->items())
                    t.lines.push_back(l.asString());
        }
        if (t.id.empty()) continue;
        out.items.push_back(std::move(t));
    }
    return out;
}

std::string loadTasks(const std::string& path, TaskTexts& out) {
    auto result = loadTasks(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

}  // namespace br
