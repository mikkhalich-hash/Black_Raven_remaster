// core/group — групповые приказы игрока.
//
// Группа здесь — это несколько выделенных юнитов, получивших один приказ.
// Строя, слотов и рангов нет: каждый участник получает обычный приказ в ту
// же клетку (или на ту же цель), что и остальные. Признак участия в группе
// (`UnitState::groupMove`, `UnitState::squadId`) нужен, чтобы отличать
// стоящих союзников своей группы от посторонних юнитов: затор из своих
// обрабатывается ожиданием/ограниченным обходом в движении.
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

// Помечает выделенных участниками новой группы (общий номер, сброс
// ожидания) и возвращает номер группы. Используется для очереди точек
// (Ctrl+ПКМ), где приказы движения выдаются по одному.
int beginGroupOrder(SimState& state, const std::vector<int>& ids);

// Отдаёт групповой приказ идти в точку: каждому выделенному назначается
// ближайшая свободная клетка остановки около точки (своя у каждого, без
// рангов и удержания строя). Если точка недостижима, берутся ближайшие
// достижимые клетки к ней.
int orderGroupMove(SimState& state, const Content& content,
                   const std::vector<int>& ids, int x, int y);

// Групповой приказ атаки: каждый выбранный юнит получает обычный приказ
// атаки на указанную цель.
int orderGroupAttack(SimState& state, const std::vector<int>& ids,
                     int targetId, bool force = false);
int orderGroupAttack(SimState& state, const Content& content,
                     const std::vector<int>& ids, int targetId,
                     bool force = false);
int orderGroupAttackBuilding(SimState& state, const std::vector<int>& ids,
                             int buildingId);
int orderGroupAttackBuilding(SimState& state, const Content& content,
                             const std::vector<int>& ids, int buildingId);

// То же без ролей/содержимого (для совместимости старых вызовов).
int orderGroupMove(SimState& state, const std::vector<int>& ids, int x, int y);

}  // namespace br
