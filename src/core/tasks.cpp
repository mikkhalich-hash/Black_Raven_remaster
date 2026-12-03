// core/tasks — тексты заданий: реализация.
//
// Подробное описание — в core/tasks.h.
//
// Зависимости: core/json.h.
#include "core/tasks.h"

#include "core/json.h"

namespace br {

const TaskText* TaskTexts::find(const std::string& id) const {
    for (const TaskText& t : items)
        if (t.id == id) return &t;
    return nullptr;
}

std::string loadTasks(const std::string& path, TaskTexts& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;
    if (!root.isArray()) return path + ": ожидался массив заданий";

    out.items.clear();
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
    return {};
}

}  // namespace br
