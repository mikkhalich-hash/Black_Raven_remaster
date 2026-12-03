// game/input_tests — проверка выбора юнита и приказа движения.
#include "game/input_tests.h"

#include <cstdio>

#include "core/sim.h"
#include "core/units.h"
#include "game/camera.h"
#include "game/selection.h"

namespace br {

int runInputTests(Content& content, std::uint32_t simSeed) {
    SimState sim = initSim(content, simSeed);
    const int side = content.mission.human;

    // Ищем рабочего игрока.
    int workerId = -1;
    for (const UnitState& u : sim.units) {
        if (!u.alive || u.owner != side) continue;
        const UnitSprite* sp = content.catalog.byId(u.type);
        if (sp && sp->role == "worker") {
            workerId = u.id;
            break;
        }
    }
    if (workerId < 0) {
        std::printf("ввод: нет рабочего\n");
        return 1;
    }

    Camera cam;
    cam.zoom = 4;
    centerCameraOnPlayer(cam, content.map, sim, side);
    const UnitState* worker = nullptr;
    for (const UnitState& u : sim.units)
        if (u.id == workerId) worker = &u;

    const float wx = float(worker->x) / float(kSubPixel);
    const float wy = float(worker->y) / float(kSubPixel);
    const float sx = cam.worldToScreenX(wx, content.map);
    const float sy = cam.worldToScreenY(wy, content.map);

    int fails = 0;
    auto check = [&](const char* what, bool ok) {
        std::printf("  %-52s %s\n", what, ok ? "ок" : "ОШИБКА");
        if (!ok) ++fails;
    };

    const int hit = unitUnderCursor(sx, sy, cam, content.map, sim, side);
    check("рабочий находится под курсором", hit == workerId);

    // Приказ идти на 4 клетки вправо и проверка сдвига.
    const int sx0 = worker->x / kCellUnits;
    const int sy0 = worker->y / kCellUnits;
    int targetX = sx0 + 4;
    int targetY = sy0;
    check("приказ движения принят",
          orderMove(sim, workerId, targetX, targetY));
    for (int t = 0; t < 250; ++t) stepSim(sim, content);
    for (const UnitState& u : sim.units)
        if (u.id == workerId) {
            check("рабочий сдвинулся",
                  u.x / kCellUnits != sx0 || u.y / kCellUnits != sy0);
        }

    std::printf("итог: %s\n", fails == 0 ? "ввод и движение работают"
                                         : "ЕСТЬ ОШИБКИ");
    return fails == 0 ? 0 : 1;
}

}  // namespace br
