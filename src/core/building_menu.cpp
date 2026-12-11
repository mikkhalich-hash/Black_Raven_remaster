// core/building_menu — реализация.
#include "core/building_menu.h"

#include "core/file_io.h"
#include "core/json.h"

namespace br {

tl::expected<BuildingMenus, LoadError> loadBuildingMenus(
    const std::string& path) {
    if (!fileExistsUtf8(path)) {
        return tl::unexpected(LoadError{LoadError::Code::NotFound, path, {},
                                        "файл не найден"});
    }

    json::Value root;
    std::string parseErr;
    if (!json::parseFile(path, root, parseErr)) {
        // parseFile возвращает "<path>: <ошибка>". Префикс пути уже в
        // LoadError.path; отделяем, чтобы старая обёртка не печатала
        // путь дважды.
        const std::string prefix = path + ": ";
        if (parseErr.compare(0, prefix.size(), prefix) == 0)
            parseErr = parseErr.substr(prefix.size());
        return tl::unexpected(LoadError{LoadError::Code::ParseError, path, {},
                                        std::move(parseErr)});
    }

    BuildingMenus out;

    const json::Value* buildings = root.find("buildings");
    if (!buildings || !buildings->isObject()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "buildings",
                                        "нет объекта buildings"});
    }

    for (const auto& kv : buildings->obj) {
        if (kv.first.empty()) {
            return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                            "buildings",
                                            "пустой ключ здания"});
        }
        std::vector<MenuAction> actions;
        std::string actionErr;
        // parseMenuActions остаётся строковым: он используется и здесь,
        // и в unit_menu. Переводить его на expected одновременно с двумя
        // load*-функциями — тот же анти-паттерн, от которого ушли в
        // пилоте. Типизация — на уровне вызывающего.
        if (!parseMenuActions(kv.second, actions, actionErr)) {
            return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                            kv.first, std::move(actionErr)});
        }
        out.byKey[kv.first] = std::move(actions);
    }
    if (out.byKey.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "buildings",
                                        "пустой список buildings"});
    }

    return out;
}

std::string loadBuildingMenus(const std::string& path, BuildingMenus& out) {
    auto result = loadBuildingMenus(path);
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
