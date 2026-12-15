// core/group — групповые приказы и строй.
//
// Зачем отдельный модуль. Приказ «идти всем в точку» нельзя выполнять
// буквально: все юниты посчитают маршрут в одну клетку и встанут друг на
// друга. Поэтому цель раздаётся по клеткам вокруг точки — строем.
//
// Правила, принятые для движения (см. docs/SIM.md):
//   * свои юниты сквозь друг друга проходят, но не встают в занятую клетку;
//   * враги блокируют и маршрут, и шаг;
//   * места строя выбираются в статически достижимой области от точки
//     приказа по дистанции маршрута, а не только кольцами;
//   * ближние бойцы получают передние места, лучники/маги/катапульты —
//     задние (роль определяется по UnitStats).
//
// Зависимости: core/sim.h.
// Потокобезопасность: работает с состоянием симуляции в одном потоке.
#pragma once

#include <vector>

#include "core/sim.h"

namespace br {

// Максимальный размер отряда: столько юнитов можно выделить и записать
// в контрольную группу. Общий предел для game/selection, UI-панели отряда
// и проверки групп при загрузке сейва.
inline constexpr int kMaxSquadSize = 48;
// Допустимый обход вокруг временных (союзных) препятствий, клетки.
inline constexpr int kFormationMaxDetourTiles = 12;

// Ранг юнита в строю отряда.
enum class SquadRank {
    Front = 0,    // ближние бойцы — впереди
    Support = 1,  // рабочие, герои, небоевые — середина
    Back = 2,     // лучники, маги, катапульты — сзади
};

// Определяет ранг строя по данным юнита (attackType/role/attackRange).
// Работает и для модов: id не зашиты.
SquadRank squadRank(const Content& content, int unitType);

// Условная «сила» ближнего бойца для порядка передних мест:
// здоровье + защита + сила удара. Больше — ближе к фронту.
int squadFrontStrength(const Content& content, int unitType);

// Свободна ли клетка для остановки: проходима и не занята живым юнитом.
//
// Вход: state — состояние; x, y — клетка; ignore — юнит, которого не считаем
//       (обычно сам идущий, -1 — считать всех).
// Выход: true, если в клетке можно встать.
//
// Внимание: функция полагается на актуальную occupancy-структуру
// (firstUnitAtCell/nextUnitInCell). После изменения позиций юнитов
// нужен state.rebuildOccupancy(); сама функция его не вызывает,
// так как принимает const SimState&.
bool cellFreeForStop(const SimState& state, int x, int y, int ignore = -1);

// Строит список клеток строя вокруг точки.
//
// Логика: BFS по статической сетке карты от точки приказа. Так отряд
// получает ближайшие по маршруту клетки, в том числе вдоль узкого
// прохода, и не уходит за стену, пока рядом есть места по эту сторону.
// Клетка попадает в список, если она проходима, не занята врагом и не
// занята посторонним союзником. Союзники из members считаются свободными:
// они получат приказ и уйдут с этих клеток.
//
// Вход: state; x,y — центр; owner — чья сторона (враги блокируют);
//       count — сколько мест нужно; members — номера юнитов текущего
//       отряда (nullptr — считать занятыми всех союзников).
// Выход: до count клеток (может быть меньше, если места кончились).
//
// Внимание: функция вызывает state.rebuildOccupancy() для актуальной
// занятости клеток, поэтому принимает неконстантное состояние.
std::vector<int> formationCells(SimState& state, int x, int y, int owner,
                                int count,
                                const std::vector<int>* members = nullptr);

// Планирует слоты для конкретных юнитов: результат параллелен ids,
// -1 — место не назначено (юнит мёртв/не найден или мест не хватило).
// Учитывает статическую достижимость, направление фронта и роли:
// Front получает передние места начиная с сильнейших по
// squadFrontStrength, Support — средние, Back — задние.
std::vector<int> planGroupSlots(SimState& state, const Content* content,
                                const std::vector<int>& ids, int x, int y,
                                int* outAnchorX = nullptr,
                                int* outAnchorY = nullptr,
                                bool ignoreEnemies = false);

// Отдаёт групповой приказ идти в точку.
//
// Логика:
//   1. Планируются слоты по достижимости и ролям (planGroupSlots).
//   2. Юниты получают приказ на свои слоты; свои члены отряда считаются
//      проходимыми на этапе выдачи приказа.
//
// Вход: state; content — правила/роли; ids — номера юнитов; x,y — точка.
// Выход: сколько юнитов получили приказ.
int orderGroupMove(SimState& state, const Content& content,
                   const std::vector<int>& ids, int x, int y);

// Групповой приказ атаки: создаёт/сохраняет formation-отряд и выдаёт
// атаку каждому выбранному юниту. В отличие от одиночного orderAttack,
// formation-признаки не снимаются.
int orderGroupAttack(SimState& state, const std::vector<int>& ids,
                     int targetId, bool force = false);
int orderGroupAttack(SimState& state, const Content& content,
                     const std::vector<int>& ids, int targetId,
                     bool force = false);
int orderGroupAttackBuilding(SimState& state, const std::vector<int>& ids,
                             int buildingId);
int orderGroupAttackBuilding(SimState& state, const Content& content,
                             const std::vector<int>& ids, int buildingId);

// Пересобирает слоты formation-отрядов после гибели участников: живые
// сдвигаются к передней линии (к ближайшему врагу), задние подтягиваются
// в освободившиеся клетки. Вызывается шагом симуляции после боя/магии.
void updateFormationSquads(SimState& state, const Content& content);

// То же без ролей (для совместимости и старых тестов): все юниты
// считаются Support и получают ближайшие слоты без разделения фронта.
int orderGroupMove(SimState& state, const std::vector<int>& ids, int x, int y);

}  // namespace br
