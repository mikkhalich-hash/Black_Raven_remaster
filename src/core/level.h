// core/level — лимиты миссии из секции LEVEL карты.
//
// Секция LEVEL (id 6) хранит JSON с объектом "sides": состояние стороны
// на старте миссии (в оригинале — w~level.asm):
//
//   hTOWER / kTOWER — макс. число типов вооружения (1..4);
//   hARC / kARC     — СТАРТОВЫЙ уровень лучников (0..2), не предел;
//   hHORSE / kHORSE — стартовый уровень коней (0..3);
//   hSHILD / kSHILD — стартовый уровень щитов (0..2);
//   hBLADE / kBLADE — стартовый уровень клинка (0..2);
//   hmaxC / kmaxC   — сколько заклинаний священника доступно (0..3);
//   hmaxW / kmaxW   — сколько заклинаний волшебника (0..3);
//   hmaxB1          — сколько стандартных зданий можно строить (0..2);
//   hmaxB2          — сколько доп. зданий (0..4);
//   hWALL           — можно ли строить стены (0/1; 17 — код кнопки
//                     частокола в панели, а не значение флага).
//
// Максимумы исследований — правила оригинала: 2 для archer/blade/shield,
// 3 для horse. Их возвращает researchLimit; h*/k* — только старт.
//
// "h*" — люди, "k*" — кунги.
//
// Важно: при MASTER = 1 (кампания за кунгов) игрок — кунги (playerSide = 1),
// а ИИ играет за людей (side = 0). При этом в оригинале процедура pntINI
// для ИИ всегда читает блок k* (kTOWER, kmaxC, kmaxW) независимо от MASTER.
// Поэтому индексация лимитов — не просто sides[side], а результат
// limitsIndexForSide: игрок берёт свой блок, ИИ — всегда sides[1].
//
// Зависимости: core/json.h.
#pragma once

#include <string>

#include "core/error.h"
#include "core/expected.h"
#include "core/tech.h"

namespace br {

// Пределы одной стороны.
struct SideLimits {
    int tower = 1;       // типов вооружения у крепости
    int archer = 0;      // СТАРТОВЫЙ уровень лука
    int horse = 0;       // стартовый уровень коней
    int shield = 0;      // стартовый уровень щитов
    int blade = 0;       // стартовый уровень клинка
    int maxCleric = 0;   // доступных заклинаний священника
    int maxWizard = 0;   // доступных заклинаний волшебника
    int maxB1 = 0;       // стандартных зданий
    int maxB2 = 0;       // доп. зданий
    int wall = 0;        // 0/1 — стены
};

// Максимумы исследований из правил оригинала.
constexpr int kMaxArcherLevel = 2;
constexpr int kMaxBladeLevel = 2;
constexpr int kMaxShieldLevel = 2;
constexpr int kMaxHorseLevel = 3;
constexpr int kMaxSpellResearchLevel = 3;
constexpr int kMaxDevelopmentLevel = 4;

// Лимиты миссии для обеих сторон.
struct LevelLimits {
    SideLimits sides[2];
    int level = 0;       // номер миссии (поле LEVEL)
    int master = 0;      // сторона игрока (MASTER)
    int levMax = 1;      // волны ИИ (levMAX)
    int lev1st = 150;    // первая волна (lev1ST)
    int levDel = 100;    // задержка волн (levDEL)
    int levTyp = 0;      // тип волн (levTYP)
    int pntX = 32;       // точка сбора (pntX)
    int pntY = 31;
    int pntDel = 22;
    int pntTar = 0;
    int peonW = 0;       // поведение крестьян (peon_W), исходное поле
    // Целевое число рабочих по профессиям (P4.2). В оригинале peon_W —
    // два байта: [0] лесорубы, [1] рудокопы. Если в уровне одно число,
    // оно задаёт лесорубов, рудокопы — 1.
    int peonWood = 2;
    int peonGold = 1;
    bool valid = false;  // секция LEVEL найдена и разобрана
};

// Разбирает JSON секции LEVEL.
//
// Вход: json — текст секции; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки (out не меняется,
//   кроме valid = false).
[[nodiscard]] tl::expected<LevelLimits, LoadError> loadLevelLimits(
    const std::string& json);

// Индекс k*-блока: техпрофиль ИИ (pntINI).
constexpr int kComputerLimitsIndex = 1;

// Индекс блока лимитов, из которого сторона берёт техпрофиль.
//
// Вход: side (0 — люди, 1 — кунги) — сторона-владелец; playerSide — сторона
//   игрока (MASTER; -1 в демо-битве, где ИИ ведёт обе стороны).
// Выход: 0 (h*) для стороны игрока, 1 (k*) для ИИ; -1 для недопустимой
//   стороны.
//
// Игрок читает свой блок: при MASTER = 0 — h*, при MASTER = 1 — k*.
// ИИ всегда читает k*-блок (sides[1]), даже когда играет за людей.
int limitsIndexForSide(int side, int playerSide);

// Предел уровня ветки исследований для стороны.
//
// Вход: limits; side (0 — люди, 1 — кунги); branchId — id ветки из
//   tech.json (archer/blade/shield/horse/cleric_spells/wizard_spells).
// Выход: максимальный уровень ветки; для неизвестной ветки — 0.
int researchLimit(const LevelLimits& limits, int side,
                  const std::string& branchId);

// Итоговый максимум исследования: фактические уровни tech.json + лимит
// миссии. Для магов лимит 0 означает «нельзя», а не «без ограничения».
int researchCap(const TechTree& tech, const LevelLimits& limits, int side,
                const std::string& branchId);

// Доступен ли тип юнита при ограничении крепости (hTOWER/kTOWER).
//
// limitsIndex — индекс блока лимитов из limitsIndexForSide (для ИИ он
// всегда kComputerLimitsIndex, даже если ИИ играет за людей).
bool isUnitAllowedByFortCap(const LevelLimits& limits, int limitsIndex,
                            int unitType);

// Доступно ли здание по лимитам миссии (hmaxB1/hmaxB2, kmaxB1/kmaxB2).
bool isBuildingAllowedByLevel(const LevelLimits& limits, int side,
                              const std::string& buildingKey);

// Минимальный уровень ветки development для постройки (0 — не требуется).
int requiredDevelopmentLevel(const std::string& buildingKey);

}  // namespace br
