// core/unit_menu — меню юнитов из assets/data/unit_menu.json.
//
// Формат: тип -> main (6 слотов) + pages (4, 5, ...). Пустой слот — null.
// Иконки — номера из ui_buttons.json / листа кнопок.
//
// Зависимости: core/json.h, <map>, <string>, <vector>.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"
#include "core/json.h"

namespace br {

// Одна кнопка меню (юнита или здания).
struct MenuAction {
    std::string kind;   // move, attack, build, research, hire, page, ...
    std::string name;   // подпись
    std::string key;    // ключ здания/ветки/информации
    std::string branch; // ветка для динамической иконки
    std::string requiredBuilding; // ключ здания, которое должно быть у стороны
    int icon = -1;      // номер в листе кнопок (фиксированный)
    int iconBase = -1;  // база иконки: iconBase + researchLevel(branch)
    int minLevel = 0;   // требуемый уже изученный уровень
    int arg = 0;        // тип юнита, страница, уровень
    int level = 0;      // целевой уровень исследования
};

struct UnitMenuDef {
    std::vector<MenuAction> main;
    std::map<int, std::vector<MenuAction>> pages;
};

struct UnitMenu {
    std::map<int, UnitMenuDef> byType;
};

// Строгий разбор неотрицательного целого из строки.
//
// Нужен для ключей JSON ("types": {"0": ...}, "pages": {"4": ...}),
// чтобы "комментарий" или "0x10" не превращались в 0 через atoi.
bool parseStrictNonNegInt(const std::string& text, int& out);

// Разбор массива кнопок меню (до 6 слотов, null — пустой слот).
//
// Используется и unit_menu, и building_menu: раньше код был продублирован.
bool parseMenuActions(const json::Value& arr, std::vector<MenuAction>& out,
                      std::string& err);

// Читает unit_menu.json, возвращая типизированный результат.
//
// Ошибки: NotFound — файла нет; ParseError — синтаксис JSON сломан;
// InvalidData — нет объекта types, тип/страница вне диапазона, пустой
// объект types, ошибка в действиях (field = ключ типа).
[[nodiscard]] tl::expected<UnitMenu, LoadError> loadUnitMenu(
    const std::string& path);

// Устаревшая обёртка. Удалить, когда grep покажет ноль вызовов старой формы.
std::string loadUnitMenu(const std::string& path, UnitMenu& out);

}  // namespace br
