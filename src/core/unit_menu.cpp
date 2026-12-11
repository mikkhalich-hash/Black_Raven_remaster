// core/unit_menu — реализация.
#include "core/unit_menu.h"

#include <limits>

#include "core/file_io.h"
#include "core/json.h"
#include "core/unit_limits.h"

namespace br {

bool parseStrictNonNegInt(const std::string& text, int& out) {
    if (text.empty()) return false;
    int value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const int digit = c - '0';
        if (value > (std::numeric_limits<int>::max() - digit) / 10)
            return false;
        value = value * 10 + digit;
    }
    out = value;
    return true;
}

bool parseMenuActions(const json::Value& arr, std::vector<MenuAction>& out,
                      std::string& err) {
    out.clear();
    if (!arr.isArray()) {
        err = "ожидался массив кнопок";
        return false;
    }
    if (arr.items().size() > 6) {
        err = "в панели не может быть больше 6 кнопок";
        return false;
    }
    for (const json::Value& item : arr.items()) {
        MenuAction a;
        if (item.isNull()) {
            out.push_back(a);   // пустой слот
            continue;
        }
        if (!item.isObject()) {
            err = "кнопка не объект";
            return false;
        }
        auto fieldStr = [&](const char* key) {
            const json::Value* v = item.find(key);
            return v ? v->asString() : std::string();
        };
        auto fieldInt = [&](const char* key, int fallback) {
            const json::Value* v = item.find(key);
            return v ? v->asInt(fallback) : fallback;
        };
        a.kind = fieldStr("kind");
        if (a.kind.empty()) {
            err = "у кнопки не задан kind";
            return false;
        }
        a.name = fieldStr("name");
        a.key = fieldStr("key");
        a.branch = fieldStr("branch");
        a.requiredBuilding = fieldStr("requires");
        a.icon = fieldInt("icon", -1);
        a.iconBase = fieldInt("icon_base", -1);
        a.minLevel = fieldInt("min_level", 0);
        a.arg = fieldInt("arg", 0);
        a.level = fieldInt("level", 0);
        out.push_back(std::move(a));
    }
    return true;
}

tl::expected<UnitMenu, LoadError> loadUnitMenu(const std::string& path) {
    if (!fileExistsUtf8(path)) {
        return tl::unexpected(LoadError{LoadError::Code::NotFound, path, {},
                                        "файл не найден"});
    }

    json::Value root;
    std::string parseErr;
    if (!json::parseFile(path, root, parseErr)) {
        // parseFile возвращает "<path>: <ошибка>"; путь уже в LoadError.path.
        const std::string prefix = path + ": ";
        if (parseErr.compare(0, prefix.size(), prefix) == 0)
            parseErr = parseErr.substr(prefix.size());
        return tl::unexpected(LoadError{LoadError::Code::ParseError, path, {},
                                        std::move(parseErr)});
    }

    UnitMenu out;

    const json::Value* types = root.find("types");
    if (!types || !types->isObject()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "types", "нет объекта types"});
    }

    for (const auto& kv : types->obj) {
        // 0..26 — типы оригинала; 27 — добавленный вручную «рыцарь (свой)».
        // Дальше — запас для модов, см. core/unit_limits.h.
        int type = -1;
        if (!parseStrictNonNegInt(kv.first, type) || type > kMaxUnitTypeId) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "types",
                "тип " + kv.first + " вне 0.." +
                    std::to_string(kMaxUnitTypeId)});
        }

        UnitMenuDef def;
        std::string actionErr;
        if (kv.second.isArray()) {
            if (!parseMenuActions(kv.second, def.main, actionErr)) {
                return tl::unexpected(LoadError{LoadError::Code::InvalidData,
                                                path, kv.first,
                                                std::move(actionErr)});
            }
        } else if (kv.second.isObject()) {
            const json::Value* main = kv.second.find("main");
            if (main) {
                if (!parseMenuActions(*main, def.main, actionErr)) {
                    return tl::unexpected(LoadError{
                        LoadError::Code::InvalidData, path, kv.first,
                        "main: " + actionErr});
                }
            }
            const json::Value* pages = kv.second.find("pages");
            if (pages && !pages->isObject()) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, kv.first,
                    "pages должен быть объектом"});
            }
            if (pages && pages->isObject()) {
                for (const auto& pageKv : pages->obj) {
                    int page = -1;
                    if (!parseStrictNonNegInt(pageKv.first, page) || page < 1) {
                        return tl::unexpected(LoadError{
                            LoadError::Code::InvalidData, path, kv.first,
                            "страница " + pageKv.first + " вне 1.."});
                    }
                    std::vector<MenuAction> actions;
                    if (!parseMenuActions(pageKv.second, actions,
                                          actionErr)) {
                        return tl::unexpected(LoadError{
                            LoadError::Code::InvalidData, path, kv.first,
                            "страница " + pageKv.first + ": " + actionErr});
                    }
                    def.pages[page] = std::move(actions);
                }
            }
        } else {
            return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                            kv.first,
                                            "не массив и не объект"});
        }
        out.byType[type] = std::move(def);
    }
    if (out.byType.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "types", "пустой объект types"});
    }

    return out;
}

std::string loadUnitMenu(const std::string& path, UnitMenu& out) {
    auto result = loadUnitMenu(path);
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
