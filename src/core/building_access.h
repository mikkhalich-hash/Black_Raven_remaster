// core/building_access — единый выбор клетки подхода к зданию.
//
// Зачем: рудник, склад и ремонт должны искаться одинаково — свободная
// достижимая клетка периметра, а не центр здания. Центр 3×3-здания
// непроходим (footprint), поэтому findPath «в центр» всегда пуст.
//
// Модуль не меняет состояние: возвращает клетку и длину пути. Резерв
// клетки — через targetX/Y после успешного приказа движения (как раньше).
//
// Зависимости: core/sim.h, core/fog.h, core/path.h.
#pragma once

namespace br {

struct SimState;
struct BuildingState;
struct FogState;

// Границы блока (footprint) здания в клетках, включительно.
// Для 2×2 якорь (cx,cy) — правый нижний угол блока, для 3×3 — центр.
struct BuildingFootprint {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
};

BuildingFootprint buildingFootprintAt(int cx, int cy, int size);

// Дистанция Чебышёва от клетки до блока: 0 — внутри блока,
// 1 — вплотную (периметр подхода), 2 — через клетку.
int buildingFootprintDistance(const BuildingFootprint& fp, int x, int y);
int buildingFootprintDistance(int cx, int cy, int size, int x, int y);

// Для чего ищется подход.
enum class BuildingUse {
    MineEntrance,  // вход в рудник (кольцо 2)
    Dropoff,       // сдача груза (периметр блока)
    Repair,        // подход к готовому зданию для ремонта
    Construction,  // подход к площадке стройки (центр хранится отдельно)
};

// Результат поиска.
struct BuildingAccess {
    int x = -1;        // клетка подхода
    int y = -1;
    int pathLen = -1;  // длина пути от рабочего; -1 — не найдено
};

// Ищет свободную достижимую клетку периметра здания.
//
// Логика:
//   1. Кольцо — клетки вплотную к блоку здания (дистанция Чебышёва 1 от
//      footprint). Для 3×3 это прежнее кольцо r = 2 вокруг центра, для
//      2×2 — реальный периметр блока (x0-1..x1+1, y0-1..y1+1 без блока),
//      а не квадрат ±2 вокруг якоря: иначе с востока/юга оставалась
//      пустая клетка между рабочим и зданием.
//   2. Клетка должна быть проходимой, не занятой стоящим юнитом/врагом и
//      не зарезервированной другим рабочим с активным приказом.
//   3. Путь считается по сетке, где стоящие союзники — препятствия
//      (идущие пропускаются), как в pickDropoffCell.
//   4. preferX/preferY (если заданы) сохраняются, если клетка всё ещё
//      валидна: защита от осцилляции между равными клетками.
//   5. requireSeen — для автопоиска: блок здания должен быть разведан.
//
// Вход:
//   state — состояние; b — здание; unitId — кто идёт;
//   use — назначение; fog — туман (может быть nullptr);
//   requireSeen — требовать разведанность блока;
//   maxPath — максимальная длина пути (0 — без ограничения);
//   preferX/preferY — текущая цель (-1 — нет).
// Выход: true, если клетка найдена; иначе false.
// Ошибки: не сообщаются; некорректные координаты дают false.
bool findBuildingAccess(const SimState& state, const BuildingState& b,
                        int unitId, BuildingUse use, const FogState* fog,
                        bool requireSeen, int maxPath, int preferX,
                        int preferY, BuildingAccess& out);

}  // namespace br
