// ui/debug_menu — отладочный экран (~ / Ё).
//
// Что позволяет (до внедрения игровых правил):
//   1. менять золото и лес игрока;
//   2. менять уровни исследований (7 веток, включая «Развитие»);
//   3. создавать юнитов и убивать выделенных;
//   4. мгновенно строить здания.
//
// Управление: вверх/вниз — строка, влево/вправо — значение (деньги/лес
// шагом 100, технологии и типы — по 1), Enter/пробел — выполнить действие,
// Esc — закрыть. Мышь: клик по строке выбирает; по действию — выполняет;
// по числовой строке левая половина «−», правая «+».
//
// Зависимости: SDL3, core/content.h, core/sim.h, render/font.h.
#pragma once

#include <SDL3/SDL.h>

#include <vector>

#include "core/content.h"
#include "core/sim.h"
#include "render/font.h"

namespace br {

// Что игрок выбрал в отладочном экране для размещения на карте.
struct DebugRequest {
    int spawnType = -1;         // создать юнита этого типа
    int buildType = -1;         // построить здание этого типа
    int finaleCamp = 0;         // 1 — финал людей, 2 — финал кунгов
    bool selectMission = false; // открыть экран выбора миссии
    bool winMission = false;    // немедленно выиграть текущую миссию
};

// --- Операции отладки (используются экраном и CLI-тестом) ---

// Выдаёт ресурсы игроку (delta может быть отрицательной).
void debugAddResources(SimState& sim, int side, const Content& content,
                       int moneyDelta, int woodDelta);

// Ставит уровень ветки исследований.
//
// Вход: branchId — id ветки из tech.json; level — 0..уровней в ветке.
void debugSetTech(SimState& sim, const Content& content, int side,
                  const std::string& branchId, int level);

// Создаёт юнита в клетке. Возвращает id или -1.
int debugSpawnUnit(SimState& sim, const Content& content, int side, int type,
                   int cx, int cy);

// Убивает выделенных (hp = 0, alive = false).
void debugKillSelected(SimState& sim, const std::vector<int>& selection);

// Мгновенно строит здание в клетке. Возвращает id или -1.
int debugBuildBuilding(SimState& sim, const Content& content, int side,
                       int type, int cx, int cy);

// Открывает экран отладки (цикл до Esc/«Закрыть»).
//
// Вход: ren; font; sim (меняется); content; map — для перевода экрана в
//   клетку; cam; side — сторона игрока.
// Выход: true, если что-то менялось (нужен пересчёт тумана); req — что
// поставить на карту (spawnType/buildType), иначе -1.
bool runDebugMenu(SDL_Renderer* ren, br::FontAtlas& font, br::SimState& sim,
                  const br::Content& content,
                  const std::vector<int>& selection, int side,
                  bool& fogEnabled, DebugRequest& req);

}  // namespace br
