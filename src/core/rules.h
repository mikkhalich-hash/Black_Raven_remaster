// core/rules — загрузка правил игры из units.json, buildings.json, tech.json.
//
// Данные готовит port/tools/gen_rules_json.py по таблицам оригинала:
//   * WLIE.A80  — HEALTH: здоровье и магия по типам юнитов;
//   * W~VAR.A80 — FORCE, DEFENC, sRANGE, sSCAN, ksSCAN;
//   * WLIB1A.A80 — bHEALT: здоровье зданий;
//   * WMISC_6.A80 — HvFrc, HvThor, tARChu/tARCkg;
//   * WLIG.A80 — vpTAB1/vpTAB2: цены построек.
//
// Зависимости: core/json.h.
// Потокобезопасность: после загрузки — только чтение.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

struct AssetManifest;

// Характеристики типа юнита.
struct UnitStats {
    int id = 0;
    std::string name;
    std::string role;

    int health = 0;      // здоровье (HP)
    int mana = 0;        // начальная магия (старший байт HEALTH)
    int attack = 0;      // сила удара (FORCE)
    int defense = 0;     // защита 0..4 (DEFENC)
    int sight = 0;       // радиус видимости (sRANGE)
    int scan = 0;        // радиус сканирования (sSCAN)
    int guardScan = 0;   // сканирование охраной (ksSCAN)

    // Как воюет: none, melee, bow, siege, spell.
    std::string attackType;

    // Звуки юнита — номера эффектов из sounds.json. -1 означает «звука нет».
    //   soundAttack — удар в ближнем бою;
    //   soundShot   — выстрел или заклинание;
    //   soundImpact — что играет при попадании (может быть несколько).
    // Тайминги атаки из WLIC.A80: сколько тиков идёт фаза удара
    // (-1 — фазы нет, тип бьёт снарядом) и сколько длится восстановление.
    int strikeTicks = -1;
    int afterStrikeTicks = 0;
    int attackTicks = 0;      // полная длительность атаки, тиков

    int shotDamage = 0;     // сила снаряда (BFORCE)
    int attackProjectile = 0;  // номер снаряда (BFORCE): 6 — катапульта
    int attackRange = 1;       // дальность атаки в клетках
    int hireTicks = 100;       // время найма (hcTIME, WLib4.ASM)
    int hireCost = 0;          // цена найма в деньгах (наше дополнение)
    int hireWood = 0;          // цена найма в лесе (лучники, катапульты)
    std::vector<std::string> requiredBuildings;  // ключи необходимых зданий
    int vision = 2;            // радиус видимости в клетках (sight + 2)
    bool leavesCorpse = true;  // оставляет ли труп
    int corpseRotTicks = 0;    // сколько тиков труп разлагается всего
    bool canRaise = false;     // умеет оживлять трупы
    int raiseMana = 60;        // сколько маны тратит оживление
    int raiseRange = 1;        // с какого расстояния (клетки)
    int soundAttack = -1;
    int soundShot = -1;
    std::vector<int> soundImpact;
};

// Каденция обычной атаки по TimIMP/TimDEL (WLIC.A80):
//   strikeTicks < 0 — фазы замаха нет (луки), цикл afterStrikeTicks + 1;
//   иначе — strikeTicks + afterStrikeTicks + 2.
// Все боевые пути (юнит↔юнит, здание, площадь) обязаны использовать эти
// функции, а не локальные max/min вокруг strikeTicks.
int unitAttackRecoverTicks(const UnitStats& st);
int unitAttackWindupTicks(const UnitStats& st);
int unitAttackCycleTicks(const UnitStats& st);

// Что здание показывает в меню кнопок.
enum class BuildingMenu {
    None = 0,      // кнопок нет (дворец, хата, шахта)
    Hire = 1,      // производство юнитов (список produces)
    Research = 2,  // исследования (список researchBranches)
};

// Описание здания.
struct BuildingInfo {
    int id = 0;
    std::string name;
    std::string key;     // латинский ключ: hut, fort, sawmill, mine...
    int health = 0;      // прочность (bHEALT)
    int tile = 0;        // номер тайла центра (78..112), 0 — неизвестен
    int buildTile = -1;  // тайл недостроенного каркаса, -1 — нет
    int icon = -1;       // иконка в листе кнопок (-1 — брать тайл)
    int size = 3;        // сторона в клетках: 3 или 2
    int owner = 0;       // 0 — люди, 1 — кунги, 2 — нейтральный
    int vision = 3;      // радиус обзора здания в клетках
    int buildTicks = 0;  // время стройки в тиках (bcTIME * 2)
    int costMoney = 0;   // цена в деньгах; 0 — не восстановлена
    int costWood = 0;    // цена в лесе
    bool hasCost = false;
    // Каких юнитов здание производит (id из units.json), в порядке кнопок.
    // Пусто — здание не производит войск (напр. кузня, церковь).
    std::vector<int> produces;
    // Иконки кнопок найма из листа кнопок (как в оригинале).
    std::vector<int> menuIcons;

    // Меню здания: что показывать в панели кнопок.
    BuildingMenu menu = BuildingMenu::None;
    std::vector<std::string> researchBranches;  // id веток tech.json
    bool menuCancel = false;                    // кнопка «Отмена»
};

// Уровень технологии: два параметра (сила/скорость и диагональ/дальность).
// Сами уровни живут в core/tech.* (TechTree), здесь больше не дублируются.

// Все правила игры.
struct Rules {
    std::vector<UnitStats> units;
    std::vector<BuildingInfo> buildings;
    // Быстрый поиск id -> индекс в units (-1 — нет); строится при загрузке.
    std::vector<int> unitIndexById;
    // Быстрый поиск id -> индекс в buildings (-1 — нет).
    std::vector<int> buildingIndexById;

    // Юнит по номеру типа.
    //
    // Вход: id — 0..kMaxUnitTypeId (core/unit_limits.h).
    const UnitStats* unit(int id) const;

    // Здание по номеру типа (включая 255 — шахта).
    const BuildingInfo* building(int id) const;

    // Здание по строковому ключу ("hut", "fort", "sawmill", ...).
    const BuildingInfo* buildingByKey(const std::string& key) const;
};

// Читает правила из каталога.
//
// Логика:
//   1. Читаются два файла: units.json и buildings.json.
//   2. Каждый разбирается тем же JSON-парсером, что и остальные данные.
//   3. Проверяются обязательные поля и диапазоны.
// tech.json грузится отдельно в core/tech (единый источник Content::tech).
//
// Вход: dir — каталог с файлами (например "assets/data").
// Выход: пустая строка при успехе; иначе текст ошибки с именем файла.
// Побочные эффекты: заполняет out.
[[nodiscard]] tl::expected<Rules, LoadError> loadRules(
    const std::string& dir);

// Загружает rules из указанных файлов units/buildings (для проверок и модов).
[[nodiscard]] tl::expected<Rules, LoadError> loadRulesFiles(
    const std::string& unitsPath, const std::string& buildingsPath);

// Загружает rules по манифесту, разрешая каждый файл отдельно (моды могут
// переопределить только units.json или только buildings.json).
[[nodiscard]] tl::expected<Rules, LoadError> loadRules(
    const AssetManifest& manifest);

}  // namespace br
