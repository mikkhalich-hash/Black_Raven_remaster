// core/building_menu — меню зданий из assets/data/building_menu.json.
//
// Ключ здания (buildings.json: key) -> до 6 кнопок. Данные описывают
// последовательность как в оригинале, а не только hire/research.
//
// Приоритет источников меню (важно для модов):
//   * если ключ здания есть в building_menu.json — его массив кнопок
//     ПОЛНОСТЬЮ заменяет меню из buildings.json (menu/produces/menuIcons/
//     researchBranches/menuCancel не смешиваются с ним);
//   * если ключа нет — HUD строит меню из полей BuildingInfo в buildings.json.
// Так мод может переопределить только конкретное здание, не трогая rules.
//
// Зависимости: core/unit_menu.h, core/json.h, <map>, <string>.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/unit_menu.h"

namespace br {

struct BuildingMenus {
    std::map<std::string, std::vector<MenuAction>> byKey;
};

// Читает building_menu.json. Ошибки — строкой; отсутствие объекта
// buildings, пустой объект buildings или пустой файл считаются ошибкой.
std::string loadBuildingMenus(const std::string& path, BuildingMenus& out);

}  // namespace br
