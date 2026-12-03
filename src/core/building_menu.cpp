// core/building_menu — реализация.
#include "core/building_menu.h"

#include "core/json.h"

namespace br {

std::string loadBuildingMenus(const std::string& path, BuildingMenus& out) {
    out.byKey.clear();
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;

    const json::Value* buildings = root.find("buildings");
    if (!buildings || !buildings->isObject())
        return path + ": нет объекта buildings";

    for (const auto& kv : buildings->obj) {
        if (kv.first.empty()) return path + ": пустой ключ здания";
        std::vector<MenuAction> actions;
        // parseMenuActions уже гарантирует не больше 6 кнопок; отдельная
        // проверка здесь была бы недостижима.
        if (!parseMenuActions(kv.second, actions, err))
            return path + ": " + kv.first + ": " + err;
        out.byKey[kv.first] = std::move(actions);
    }
    if (out.byKey.empty()) return path + ": пустой список buildings";
    return {};
}

}  // namespace br
