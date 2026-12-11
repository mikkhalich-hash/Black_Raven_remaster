// core/corpses — таблица трупов: реализация.
//
// Подробное описание — в core/corpses.h.
#include "core/corpses.h"
#include "core/file_io.h"

#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

// Разумные пределы: защита от переполнения offset + view*frameBytes
// в рендере и от гигантских кадров.
constexpr int kMaxSpriteDim   = 256;
constexpr int kMaxFrameBytes  = 64 * 1024;
constexpr int kMaxOffset      = 1 << 28;   // 256 МиБ

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

}  // namespace

tl::expected<CorpseTable, LoadError> loadCorpses(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;

    CorpseTable out;
    if (const json::Value* sp = root.find("sprite")) {
        out.file = fieldStr(*sp, "file");
        if (const json::Value* png = sp->find("png"))
            out.png = png->asString();
        out.offset = fieldInt(*sp, "offset", 0);
        out.width = fieldInt(*sp, "width", 32);
        out.height = fieldInt(*sp, "height", 16);
        out.frameBytes = fieldInt(*sp, "frame_bytes", 64);
        if (out.width <= 0 || out.height <= 0 || out.frameBytes <= 0 ||
            out.width > kMaxSpriteDim || out.height > kMaxSpriteDim ||
            out.frameBytes > kMaxFrameBytes) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "sprite",
                "некорректная геометрия спрайта (width/height/frame_bytes)"});
        }
        if (out.offset < 0 || out.offset > kMaxOffset) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "sprite",
                "смещение спрайта вне 0.." + std::to_string(kMaxOffset)});
        }
    }
    if (const json::Value* big = root.find("big")) {
        out.bigView = fieldInt(*big, "view", -1);
        out.bigFile = fieldStr(*big, "file");
        if (const json::Value* png = big->find("png"))
            out.bigPng = png->asString();
        out.bigOffset = fieldInt(*big, "offset", 0);
        out.bigWidth = fieldInt(*big, "width", 24);
        out.bigHeight = fieldInt(*big, "height", 24);
        out.bigFrameBytes = fieldInt(
            *big, "frame_bytes",
            ((out.bigWidth + 7) / 8) * out.bigHeight * 2);
        if (out.bigWidth <= 0 || out.bigHeight <= 0 ||
            out.bigFrameBytes <= 0 || out.bigWidth > kMaxSpriteDim ||
            out.bigHeight > kMaxSpriteDim ||
            out.bigFrameBytes > kMaxFrameBytes) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "big",
                "некорректная геометрия крупного спрайта"});
        }
        if (out.bigOffset < 0 || out.bigOffset > kMaxOffset) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "big",
                "смещение крупного спрайта вне 0.." +
                    std::to_string(kMaxOffset)});
        }
    }
    if (out.file.empty() && out.png.empty()) {
        return tl::unexpected(LoadError{
            LoadError::Code::InvalidData, path, "",
            "не указан источник спрайтов для обычных трупов"});
    }

    // Файл спрайтов ищем рядом с json: в данных путь относительный
    // (wmisc.dat), а игра запускается из каталога port.
    auto resolvePath = [&path](const std::string& name) {
        if (name.empty()) return std::string();
        if (!isSafeRelativePath(name)) return std::string();
        const std::string resolved = resolveRelativePath(path, name);
        if (!resolved.empty()) return resolved;
        // Рядом с json файла нет; пробуем как есть от корня проекта —
        // только если файл реально существует.
        return fileExistsUtf8(name) ? name : std::string();
    };
    out.file = resolvePath(out.file);
    out.png = resolvePath(out.png);
    out.bigFile = resolvePath(out.bigFile);
    out.bigPng = resolvePath(out.bigPng);
    if (out.file.empty() && out.png.empty()) {
        return tl::unexpected(LoadError{
            LoadError::Code::InvalidData, path, "",
            "не найден файл спрайтов для обычных трупов"});
    }

    if (const json::Value* list = root.find("views")) {
        for (const json::Value& item : list->items()) {
            CorpseView v;
            v.ticks = fieldInt(item, "ticks", 1);
            const json::Value* nxt = item.find("next");
            v.next = (nxt && !nxt->isNull()) ? nxt->asInt(-1) : -1;
            if (v.ticks <= 0) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "views",
                    "у вида нулевое время фазы"});
            }
            out.views.push_back(v);
        }
    }
    if (out.views.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "views", "пустой список видов"});
    }
    if (out.bigView >= 0) {
        if (std::size_t(out.bigView) >= out.views.size()) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "big",
                "крупный труп ссылается на несуществующий вид " +
                    std::to_string(out.bigView)});
        }
        if (out.bigPng.empty() && out.bigFile.empty()) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "big",
                "у крупного трупа нет ни png, ни файла"});
        }
    }

    // Проверяем ссылки на следующую фазу.
    for (std::size_t i = 0; i < out.views.size(); ++i) {
        const int nxt = out.views[i].next;
        if (nxt >= 0 && std::size_t(nxt) >= out.views.size()) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "views",
                "вид " + std::to_string(i) + " ссылается на " +
                    std::to_string(nxt)});
        }
    }

    if (const json::Value* map = root.find("type_to_view")) {
        for (const json::Value& item : map->items()) {
            const int view = item.asInt(-1);
            if (view < 0 || std::size_t(view) >= out.views.size()) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "type_to_view",
                    "тип ссылается на несуществующий вид " +
                        std::to_string(view)});
            }
            out.typeToView.push_back(view);
        }
    }
    if (out.typeToView.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "type_to_view",
                                        "пустое соответствие типов"});
    }
    // 27 типов оригинала (0..26); тип 27 — добавленный «рыцарь», для него
    // труп не обязателен, поэтому проверяем именно 27 записей.
    if (out.typeToView.size() < 27) {
        return tl::unexpected(LoadError{
            LoadError::Code::InvalidData, path, "type_to_view",
            "type_to_view покрывает " +
                std::to_string(out.typeToView.size()) + " типов вместо 27"});
    }

    return out;
}

std::string loadCorpses(const std::string& path, CorpseTable& out) {
    auto result = loadCorpses(path);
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
