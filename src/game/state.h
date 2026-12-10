// game/state — единое состояние интерфейса (AppState).
//
// Раньше состояние выбора и панели жило россыпью глобальных переменных в
// game/selection.cpp и ui/hud.cpp (gSelection, gGroups, gSelectedBuilding,
// рамка, флаги клика, страница меню). Теперь это одна структура AppState,
// объявленная здесь и определённая в selection.cpp; модули обращаются к
// ней через GameSession::appState().
//
// Зависимости: только стандартная библиотека.
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <vector>

// Всё состояние интерфейса игры.
struct AppState {
    // Текущее выделение: id живых своих юнитов; первый — «главный».
    std::vector<int> selection;

    // Группы 1..9 и 0 (10 слотов): Ctrl+цифра запоминает, цифра выбирает.
    std::vector<int> groups[10];

    // Выбранное здание (id) или -1.
    int selectedBuilding = -1;
    // Отладка: 0 — нет, 1 — ставим юнита, 2 — ставим здание.
    int debugPlace = 0;
    int debugPlaceType = -1;

    // Рамка выделения: тянется мышью.
    bool boxActive = false;    // кнопка зажата
    bool boxDragging = false;  // уже протянули дальше порога
    float boxX0 = 0.0f;
    float boxY0 = 0.0f;
    float boxX1 = 0.0f;
    float boxY1 = 0.0f;

    // Клик пришёлся по зданию или по кнопке панели: отпускание не должно
    // снимать выбор и искать юнита.
    bool buildingClick = false;
    bool commandClick = false;

    // Страница меню команд: 0 — основная, 1 — список построек, 2 — добыча.
    int cmdPage = 0;

    // Выбранное заклинание, ожидающее цели (10..21); -1 — режим выключен.
    int pendingSpell = -1;
    // Режим приказа после кнопки панели: 0 — нет, 1 — идти, 2 — атака, 3 — ремонт.
    int pendingOrder = 0;
    // Ожидание клетки для постройки дороги.
    bool pendingPath = false;
    // Ожидание клетки для постройки частокола.
    bool pendingWall = false;
};
