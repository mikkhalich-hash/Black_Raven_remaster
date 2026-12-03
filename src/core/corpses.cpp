// core/corpses — таблица трупов: реализация.
//
// Подробное описание — в core/corpses.h.
#include "core/corpses.h"
#include "core/file_io.h"

#include <cstdio>

#include "core/json.h"

namespace br {

namespace {

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

std::string loadCorpses(const std::string& path, CorpseTable& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;

    if (const json::Value* sp = root.find("sprite")) {
        out.file = fieldStr(*sp, "file");
        if (const json::Value* png = sp->find("png"))
            out.png = png->asString();
        out.offset = fieldInt(*sp, "offset", 0);
        out.width = fieldInt(*sp, "width", 32);
        out.height = fieldInt(*sp, "height", 16);
        out.frameBytes = fieldInt(*sp, "frame_bytes", 64);
    }
    if (const json::Value* big = root.find("big")) {
        out.bigView = fieldInt(*big, "view", -1);
        out.bigFile = fieldStr(*big, "file");
        if (const json::Value* png = big->find("png"))
            out.bigPng = png->asString();
        out.bigOffset = fieldInt(*big, "offset", 0);
        out.bigWidth = fieldInt(*big, "width", 24);
        out.bigHeight = fieldInt(*big, "height", 24);
        out.bigFrameBytes = fieldInt(*big, "frame_bytes",
                                     out.bigWidth / 8 * out.bigHeight * 2);
    }
    if (out.file.empty() && out.png.empty())
        return path + ": не указан источник спрайтов для обычных трупов";

    // Файл спрайтов ищем рядом с json: в данных путь относительный
    // (wmisc.dat), а игра запускается из каталога port.
    out.file = resolveRelativePath(path, out.file);
    out.png = resolveRelativePath(path, out.png);
    out.bigFile = resolveRelativePath(path, out.bigFile);
    out.bigPng = resolveRelativePath(path, out.bigPng);
    if (out.file.empty() && out.png.empty())
        return path + ": не найден файл спрайтов для обычных трупов";

    out.views.clear();
    if (const json::Value* list = root.find("views")) {
        for (const json::Value& item : list->items()) {
            CorpseView v;
            v.ticks = fieldInt(item, "ticks", 1);
            const json::Value* nxt = item.find("next");
            v.next = (nxt && !nxt->isNull()) ? nxt->asInt(-1) : -1;
            if (v.ticks <= 0) return path + ": у вида нулевое время фазы";
            out.views.push_back(v);
        }
    }
    if (out.views.empty()) return path + ": пустой список видов";
    if (out.bigView >= 0) {
        if (std::size_t(out.bigView) >= out.views.size())
            return path + ": крупный труп ссылается на несуществующий вид " +
                   std::to_string(out.bigView);
        if (out.bigPng.empty() && out.bigFile.empty())
            return path + ": у крупного трупа нет ни png, ни файла";
    }

    // Проверяем ссылки на следующую фазу.
    for (std::size_t i = 0; i < out.views.size(); ++i) {
        const int nxt = out.views[i].next;
        if (nxt >= 0 && std::size_t(nxt) >= out.views.size())
            return path + ": вид " + std::to_string(i) + " ссылается на " +
                   std::to_string(nxt);
    }

    out.typeToView.clear();
    if (const json::Value* map = root.find("type_to_view")) {
        for (const json::Value& item : map->items()) {
            const int view = item.asInt(-1);
            if (view < 0 || std::size_t(view) >= out.views.size())
                return path + ": тип ссылается на несуществующий вид " +
                       std::to_string(view);
            out.typeToView.push_back(view);
        }
    }
    if (out.typeToView.empty()) return path + ": пустое соответствие типов";
    // 27 типов оригинала (0..26); тип 27 — добавленный «рыцарь», для него
    // труп не обязателен, поэтому проверяем именно 27 записей.
    if (out.typeToView.size() < 27)
        return path + ": type_to_view покрывает " +
               std::to_string(out.typeToView.size()) + " типов вместо 27";

    return {};
}

int corpseViewForType(const CorpseTable& table, int type) {
    if (type < 0 || std::size_t(type) >= table.typeToView.size()) return -1;
    return table.typeToView[std::size_t(type)];
}

int corpsePhaseTicks(const CorpseTable& table, int view) {
    if (view < 0 || std::size_t(view) >= table.views.size()) return 0;
    return table.views[std::size_t(view)].ticks;
}

int corpseNextView(const CorpseTable& table, int view) {
    if (view < 0 || std::size_t(view) >= table.views.size()) return -1;
    return table.views[std::size_t(view)].next;
}

}  // namespace br
