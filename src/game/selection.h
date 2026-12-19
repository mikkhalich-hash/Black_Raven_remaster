// game/selection — выделение юнитов, группы, рамка, попадание под курсор.
//
// Состояние выбора хранится в AppState (game/state.h) и принадлежит
// GameSession; глобального синглтона нет.
// Функции перевода экранных координат в мир используют методы камеры
// (Camera::screenToWorld*), поэтому offX/offY больше не пересчитываются
// вручную в каждой функции.
//
// Зависимости: game/camera.h, core/map.h, core/sim.h.
// Потокобезопасность: не требуется (главный поток).
#pragma once

#include <vector>

#include "core/map.h"
#include "core/sim.h"
#include "game/camera.h"
#include "game/state.h"

// Ищет юнита под курсором по пиксельному расстоянию.
//
// Логика: точка экрана переводится в пиксели мира, затем ищется ближайший
// юнит нужной стороны в пределах половины клетки.
//
// Вход: x, y — точка в окне; cam; map; sim; owner — чья сторона (-1 — любая).
// Выход: id юнита или -1.
int unitUnderCursor(float x, float y, const Camera& cam, const br::MapData& map,
                    const br::SimState& sim, int owner);

// Ищет труп под курсором (для приказа оживления). Логика как у unitUnderCursor.
int corpseUnderCursor(float x, float y, const Camera& cam, const br::MapData& map,
                      const br::SimState& sim);

// Запоминает выделение в группу index (0..9): только живых.
//
// Вход: app — состояние интерфейса; index; sim; selection.
// Выход: сколько записано.
int assignGroup(AppState& app, int index, const br::SimState& sim,
                const std::vector<int>& selection);

// Возвращает живых участников группы index и чистит мёртвых.
//
// Вход: app; index; sim. Выход: список id живых участников.
std::vector<int> selectGroup(AppState& app, int index, const br::SimState& sim);

// Удаляет из текущего выделения погибших/исчезнувших юнитов.
// Возвращает число удалённых id.
int pruneDeadSelection(AppState& app, const br::SimState& sim);

// Выделяет всех живых юнитов стороны того же типа (или роли рабочего),
// видимых в игровой области экрана (до br::kMaxSquadSize, anchorId — первый).
int selectSameTypeOnScreen(const br::SimState& sim, const br::Content& content,
                           const Camera& cam, const br::MapData& map, int side,
                           int anchorId, float viewRight, float viewBottom,
                           std::vector<int>& selection);

// Номер группы (0..9), в которой состоит юнит; -1 — ни в одной.
int groupOfUnit(const AppState& app, int id);

// Номер группы главного выделенного юнита; -1 — ни в одной.
int groupOfSelection(const AppState& app);

// Массив «id юнита -> номер группы 1..9 (0 — не в группе)».
//
// Зачем: слой render не должен обращаться к AppState. Игра считает массив один
// раз перед отрисовкой и передаёт его в drawScene для бейджей на спрайтах.
std::vector<int> unitGroupBadges(const AppState& app, const br::SimState& sim);
void fillUnitGroupBadges(const AppState& app, const br::SimState& sim,
                         std::vector<int>& out);

// Начинает рамку выделения в точке (x, y).
void boxBegin(AppState& app, float x, float y);

// Обновляет второй угол рамки при движении мыши (порог 5 px — boxMove).
void boxMove(AppState& app, float x, float y);

// Выбирает всех своих юнитов в прямоугольнике рамки.
//
// Вход: sim; cam; map; side; selection — куда сложить.
// Выход: сколько юнитов выделено.
int selectInBox(const AppState& app, const br::SimState& sim, const Camera& cam,
                const br::MapData& map, int side, bool additive,
                std::vector<int>& selection);
