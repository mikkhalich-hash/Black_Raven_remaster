// core/tech — дерево исследований и улучшений.
//
// Источник — ASM80:
//   * HFCvar/HFCdat (WLIH.A80) — список исследований и предельные уровни;
//   * hcTIME (WLIB4.A80) — время каждого исследования в тиках;
//   * bvUPGR/bvUPG1/bvTBch/bvTBwz (WLIG.A80) — цены;
//   * HvFrc/cSHILD/cARC/HvThor (WMISC_6.A80) — что даёт уровень.
//
// Данные лежат в assets/data/tech.json.
//
// Зависимости: core/json.h.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Итоговая строка cARC для одной фракции: значения действуют на этом
// уровне исследования вместо базовых характеристик юнита.
struct ArcherTechStep {
    int shotDamage = 0;  // сила стрелы
    int attackRange = 0; // дальность атаки в клетках
    int scan = 0;        // радиус обнаружения
};

// Один уровень исследования.
struct TechStep {
    int level = 0;
    int cost = 0;        // цена в деньгах
    int time = 0;        // время в тиках счётчика производства
    int warriorForce = 0;    // сила удара воина
    int horsemanForce = 0;   // сила удара конника
    int defense = 0;         // защита
    int shotDamage = 0;      // сила стрелы
    int vision = 0;          // радиус видимости
    int scan = 0;            // радиус обнаружения
    int speed = 0;           // скорость коней

    // Ветка archer хранит две разные таблицы оригинала: tARChu и tARCkg.
    // При наличии этих полей effectiveShot/attackRange/радиус обнаружения
    // используют их абсолютные значения для своей фракции.
    ArcherTechStep humanArcher;
    ArcherTechStep kungArcher;
    bool hasArcherSides = false;
};

// Ветка исследований.
struct Research {
    std::string id;         // "blade", "shield", ...
    std::string name;       // человекочитаемое имя
    std::string building;   // где исследуется
    int buildingType = -1;  // номер типа здания
    std::string effect;     // что даёт
    std::vector<TechStep> levels;
};

// Всё дерево.
struct TechTree {
    std::vector<Research> research;
    // Базовые значения без исследований.
    int baseWarriorForce = 3;
    int baseHorsemanForce = 4;
    int baseArcherShot = 3;
    int baseDefense = 0;
    int baseHorseSpeed = 2;
};

// Читает tech.json.
//
// Логика: разбираются ветки, их уровни и базовые значения. Проверяется,
// что уровни идут по возрастанию и что цены и время не отрицательные.
//
// Вход: path; out — куда записать.
// Выход: пустая строка при успехе, иначе текст ошибки.
[[nodiscard]] tl::expected<TechTree, LoadError> loadTech(
    const std::string& path);

// Ищет ветку по идентификатору.
//
// Вход: tree; id.
// Выход: указатель на ветку или nullptr.
const Research* findResearch(const TechTree& tree, const std::string& id);

// Фактический максимум уровней ветки в tech.json (0 — ветки/уровней нет).
int techMaxLevel(const TechTree& tree, const std::string& id);

// Номер ветки в дереве (позиция в tech.json).
//
// Внимание: порядок веток в tech.json совпадает с полями SideResearch
// (archer, blade, shield, horse, cleric, wizard, development) — на этом
// держится researchLevel/researchAddLevel; менять порядок нельзя.
//
// Вход: tree; id ветки.
// Выход: 0..N-1 или -1, если ветки нет.
int researchIndex(const TechTree& tree, const std::string& id);

// Уровень исследования: что даёт при данном числе уровней.
//
// Вход: tree; id ветки; level — сколько уровней уже изучено (0 — ничего).
// Выход: значения уровня (при 0 — базовые), пустая структура если ветки нет.
TechStep techLevelFor(const TechTree& tree, const std::string& id, int level);

// Возвращает строку cARC для фракции юнита: 0 — люди, 1 — кунги.
// level == 0 означает отсутствие исследования: поля нулевые, вызывающий
// код сохраняет базовые характеристики из UnitStats.
ArcherTechStep archerTechFor(const TechTree& tree, int faction, int level);

}  // namespace br
