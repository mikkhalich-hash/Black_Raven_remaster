// core/level_file — метаданные уровня из JSON-файла (без разбора карты).
//
// Зачем отдельная структура. Карта живёт в MapData (тайлы, стартовые юниты),
// а всё остальное из level_*.json (кампания, MASTER, биом, музыка, стартовые
// ресурсы, условие победы) нужно и загрузчику контента, и меню миссий, и
// скриптам кампании. Держим это здесь, чтобы MapData не разрасталась
// игровыми полями.
//
// Зависимости: <string>, <vector>.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

#include "core/error.h"
#include "core/expected.h"

namespace br {

// Предварительное объявление: loadLevelFileFromJson принимает уже
// разобранный объект (его разбирает loadLevelJson для карты), чтобы
// не читать файл дважды. Полное определение — в core/json.h, который
// подключается только в .cpp.
namespace json {
struct Value;
}

// Сторона игрока (params.MASTER). 0 — люди, 1 — кунги.
enum class Side : int { Human = 0, Kung = 1 };

// Тип карты (LEV_T). 0 — поверхность, 1 — подземелье.
enum class MapType : int { Surface = 0, Underground = 1 };

// Биом (fsLAND). 1 — лес, 2 — равнины, 3 — пустыня, 4 — зима.
enum class Biome : int { Forest = 1, Plains = 2, Desert = 3, Winter = 4 };

// Условие завершения миссии, выведенное из logic.end_condition.
enum class EndCondition {
    Standard = 0,     // обычное: победить врага / потерять всех
    CaveExit = 1,     // подземелье: князь/Гризольда дошли до выхода
    BuildSevenHouses = 2,  // миссия 1: семь готовых изб
    WaveActivation = 3,    // миссия 113: волны по 16 юнитов
    TimedAssault = 4,      // миссия 208: штурм по времени
    BossPatch = 5,         // миссия 114: патч «Талабрук», урон 200
};

// Метаданные одного уровня.
//
// Заполняется двумя путями:
//   * loadLevelFile(path, out) — меню миссий, только метаданные;
//   * loadLevelFileFromJson(root, path, out) — вызывается из
//     loadLevelJson после разбора карты (файл уже прочитан один раз).
// Поля map/units/objects в LevelFile отсутствуют намеренно: их место —
// в MapData, которую заполняет loadLevelJson.
struct LevelFile {
    bool valid = false;
    bool fromJson = false;     // true — уровень пришёл из level_*.json (кампания)
    std::string path;          // откуда прочитан JSON
    std::string name;          // имя карты (stem files.map), например w101_s4
    std::string campaign;      // human / kung
    int number = 0;            // номер миссии 1..99
    Side master = Side::Human; // сторона игрока
    MapType mapType = MapType::Surface;
    Biome biome = Biome::Forest;
    int music = 0;             // fsMUS: номер трека
    int startMoney = 0;
    int startWood = 0;
    // start.known_spells: сколько уровней школ уже известно игроку на старте
    // миссии (0..3, ограничивается пределом hmaxC/hmaxW или k*).
    int knownCleric = 0;
    int knownWizard = 0;
    int color = 0;             // COLOR из params
    int difficult = 0;         // DIFFICULT (если задан в JSON-уровне)
    int owner = 0;             // владелец/MASTER из params
    int levMax = 1;            // волны ИИ: число волн (levMAX)
    int lev1st = 150;          // первая волна (lev1ST)
    int levDel = 100;          // задержка волн (levDEL)
    int levTyp = 0;            // тип волн (levTYP)
    int pntX = 32;             // точка сбора (pntX)
    int pntY = 31;
    int pntDel = 22;
    int pntTar = 0;
    int peonW = 0;
    std::string endCondition;  // строка из JSON: build_7_houses, cave_exit, ...
    EndCondition end = EndCondition::Standard;
    std::vector<std::string> patterns;
    std::vector<std::string> taskLines;   // строки брифинга как есть
    std::string sourceMap;     // files.map (w101_s4.MAP)

    // Удобные проверки.
    bool underground() const { return mapType == MapType::Underground; }
    bool playerIsKung() const { return master == Side::Kung; }
};

// Читает метаданные уровня из уже разобранного JSON-объекта.
//
// Логика:
//   1. root должен быть объектом схемы black-raven.level/1.
//   2. Метаданные извлекаются из files (map), params (MASTER, fsLAND, …),
//      start (lev_t, money, wood), task.lines, logic (end_condition,
//      patterns).
//   3. Числовые/enum-поля валидируются по диапазонам.
//   4. Карта, юниты и объекты НЕ разбираются — это делает loadLevelJson.
//
// Вход: root — разобранный JSON; path — путь для сообщений об ошибках;
//       out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки с именем поля.
//
// Контракт: при ошибке out.valid = false, остальные поля не трогаются.
[[nodiscard]] tl::expected<LevelFile, LoadError> loadLevelFileFromJson(
    const json::Value& root, const std::string& path);

// Читает level_*.json в LevelFile (метаданные без карты).
//
// Удобный враппер: json::parseFile + loadLevelFileFromJson.
// Для меню миссий, где карта не нужна.
//
// Вход: path — путь к level_*.json; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
[[nodiscard]] tl::expected<LevelFile, LoadError> loadLevelFile(
    const std::string& path);

// Переводит строку end_condition в перечисление. Поддерживает точные
// значения, префиксы с «_» и составные условия через «+»; standard и
// отключённые anti_tamper_* игнорируются, неизвестные или конфликтующие
// токены дают Standard.
EndCondition parseEndCondition(const std::string& text);

// Человекочитаемое имя условия (для отладки и меню).
const char* endConditionName(EndCondition value);

}  // namespace br
