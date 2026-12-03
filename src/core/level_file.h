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

namespace br {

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
struct LevelFile {
    bool valid = false;
    bool fromJson = false;     // true — уровень пришёл из level_*.json (кампания)
    std::string path;          // откуда прочитан JSON
    std::string name;          // имя карты (stem files.map), например w101_s4
    std::string campaign;      // human / kung
    int number = 0;            // номер миссии 1..99
    int master = 0;            // сторона игрока: 0 — люди, 1 — кунги
    int mapType = 0;           // 0 — поверхность, 1 — подземелье (LEV_T)
    int biome = 1;             // fsLAND: 1 лес, 2 равнины, 3 пустыня, 4 зима
    int music = 0;             // fsMUS: номер трека
    int startMoney = 0;
    int startWood = 0;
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
    bool underground() const { return mapType == 1; }
    bool playerIsKung() const { return master == 1; }
};

// Переводит строку end_condition в перечисление.
EndCondition parseEndCondition(const std::string& text);

// Человекочитаемое имя условия (для отладки и меню).
const char* endConditionName(EndCondition value);

}  // namespace br
