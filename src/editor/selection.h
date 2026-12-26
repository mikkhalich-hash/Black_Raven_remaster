// editor/selection — выбор объектов и удаление выбранного.
#pragma once

namespace ed {

bool hasSelectedUnit();
bool hasSelectedBuilding();
bool canDeleteCurrentSelection();
bool deleteSelectedObject();
bool selectUnitAt(int x, int y);
bool selectBuildingAt(int x, int y);
bool selectTriggerAtZoneCell(int x, int y);
void clearUnitBuildingSelection();

}  // namespace ed
