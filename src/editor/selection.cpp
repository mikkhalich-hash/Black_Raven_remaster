// editor/selection — выбор объектов и удаление выбранного.
#include "editor/selection.h"

#include <string>

#include "core/map.h"
#include "editor/editor_state.h"
#include "editor/operations.h"

namespace ed {

bool hasSelectedUnit() {
    return gEdit.selectedUnit >= 0 &&
           gEdit.selectedUnit < int(gEdit.doc.map.units.size());
}

bool hasSelectedBuilding() {
    if (gEdit.selectedBuildingX < 0 || gEdit.selectedBuildingY < 0)
        return false;
    const int tile = gEdit.doc.map.tile(
        std::uint16_t(gEdit.selectedBuildingX),
        std::uint16_t(gEdit.selectedBuildingY));
    return tile >= 78 && tile <= 112;
}

bool canDeleteCurrentSelection() {
    switch (gEdit.mode) {
        case ModeUnits: return hasSelectedUnit();
        case ModeBuildings: return hasSelectedBuilding();
        case ModeZones:
            return gEdit.selectedZone >= 0 &&
                   gEdit.selectedZone < int(gEdit.doc.mission.zones.size());
        case ModeTriggers:
            return gEdit.selectedTrigger >= 0 &&
                   gEdit.selectedTrigger <
                       int(gEdit.doc.mission.triggers.size());
        default: return false;
    }
}

void clearUnitBuildingSelection() {
    gEdit.selectedUnit = -1;
    gEdit.selectedBuildingX = -1;
    gEdit.selectedBuildingY = -1;
}

bool selectUnitAt(int x, int y) {
    for (int i = 0; i < int(gEdit.doc.map.units.size()); ++i) {
        const br::UnitRecord& u = gEdit.doc.map.units[std::size_t(i)];
        if (u.x == x && u.y == y) {
            gEdit.selectedUnit = i;
            gEdit.selectedZone = -1;
            gEdit.selectedTrigger = -1;
            gEdit.doc.status = "выбран юнит: тип " +
                std::to_string(int(u.type)) + ", сторона " +
                std::to_string(int(u.owner));
            return true;
        }
    }
    gEdit.selectedUnit = -1;
    gEdit.doc.status = "здесь нет юнита";
    return false;
}

bool selectBuildingAt(int x, int y) {
    int cx = 0;
    int cy = 0;
    if (!br::buildingCenterAt(gEdit.doc.map, x, y, &cx, &cy)) {
        gEdit.selectedBuildingX = -1;
        gEdit.selectedBuildingY = -1;
        gEdit.doc.status = "здесь нет здания";
        return false;
    }
    gEdit.selectedBuildingX = cx;
    gEdit.selectedBuildingY = cy;
    gEdit.selectedZone = -1;
    gEdit.selectedTrigger = -1;
    const int tile = gEdit.doc.map.tile(std::uint16_t(cx),
                                         std::uint16_t(cy));
    std::string name;
    for (const BuildingBrush& brush : gBuildings)
        if (brush.center == tile) {
            name = brush.name;
            break;
        }
    gEdit.doc.status = name.empty()
        ? "выбрано здание (тайл " + std::to_string(tile) + ")"
        : "выбрано здание: " + name;
    return true;
}

bool selectTriggerAtZoneCell(int x, int y) {
    const int zi = zoneIndexAt(gEdit.doc.mission, x, y);
    if (zi < 0) {
        gEdit.doc.status = "здесь нет зоны триггера";
        return false;
    }
    const int zoneId = gEdit.doc.mission.zones[std::size_t(zi)].id;
    int picked = -1;
    for (int i = 0; i < int(gEdit.doc.mission.triggers.size()); ++i) {
        const br::Trigger& t =
            gEdit.doc.mission.triggers[std::size_t(i)];
        if (t.zone != zoneId) continue;
        picked = i;
        if (i == gEdit.selectedTrigger) break;
    }
    if (picked < 0) {
        gEdit.selectedTrigger = -1;
        gEdit.doc.status = "у этой зоны нет триггеров";
        return false;
    }
    gEdit.selectedTrigger = picked;
    gEdit.selectedZone = -1;
    gEdit.doc.status = "выбран триггер " +
        std::to_string(gEdit.doc.mission.triggers[std::size_t(picked)].id);
    return true;
}

bool deleteSelectedObject() {
    if (gEdit.mode == ModeTerrain) return false;
    std::string err;
    if (gEdit.mode == ModeUnits) {
        if (!hasSelectedUnit()) {
            gEdit.doc.status = "юнит не выбран";
            return false;
        }
        if (gEdit.lockUnits) {
            gEdit.doc.status = "юниты заблокированы";
            return false;
        }
        const br::UnitRecord& u = gEdit.doc.map.units[
            std::size_t(gEdit.selectedUnit)];
        const int x = u.x;
        const int y = u.y;
        if (!eraseUnit(gEdit.doc, x, y)) {
            gEdit.selectedUnit = -1;
            gEdit.doc.status = "ошибка: юнит не найден";
            return false;
        }
        gEdit.selectedUnit = -1;
        gEdit.doc.status = "юнит удалён";
        return true;
    }
    if (gEdit.mode == ModeBuildings) {
        if (!hasSelectedBuilding()) {
            gEdit.doc.status = "здание не выбрано";
            return false;
        }
        if (gEdit.lockBuildings) {
            gEdit.doc.status = "здания заблокированы";
            return false;
        }
        const int cx = gEdit.selectedBuildingX;
        const int cy = gEdit.selectedBuildingY;
        if (!eraseBuilding(gEdit.doc, cx, cy)) {
            gEdit.selectedBuildingX = -1;
            gEdit.selectedBuildingY = -1;
            gEdit.doc.status = "ошибка: здание не найдено";
            return false;
        }
        gEdit.selectedBuildingX = -1;
        gEdit.selectedBuildingY = -1;
        gEdit.doc.status = "здание удалено";
        return true;
    }
    if (gEdit.mode == ModeZones) {
        if (gEdit.selectedZone < 0 ||
            gEdit.selectedZone >= int(gEdit.doc.mission.zones.size())) {
            gEdit.doc.status = "зона не выбрана";
            return false;
        }
        if (!removeZone(gEdit.doc, gEdit.selectedZone, &err)) {
            gEdit.doc.status = "ошибка: " + err;
            return false;
        }
        gEdit.selectedZone = -1;
        gEdit.doc.status = "зона удалена";
        return true;
    }
    if (gEdit.mode == ModeTriggers) {
        if (gEdit.selectedTrigger < 0 ||
            gEdit.selectedTrigger >= int(gEdit.doc.mission.triggers.size())) {
            gEdit.doc.status = "триггер не выбран";
            return false;
        }
        if (!removeTrigger(gEdit.doc, gEdit.selectedTrigger)) {
            gEdit.doc.status = "ошибка: триггер не удалён";
            return false;
        }
        gEdit.selectedTrigger = -1;
        gEdit.doc.status = "триггер удалён";
        return true;
    }
    return false;
}

}  // namespace ed
