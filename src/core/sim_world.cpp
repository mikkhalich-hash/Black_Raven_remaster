// core/sim_world — синхронизация событий симуляции с картой и сеткой пути.
#include "core/sim_world.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "core/map.h"
#include "core/path.h"

namespace br {

void applyFelledTrees(br::SimState& sim, br::Content& content) {
    if (sim.felledTrees.empty()) return;

    constexpr std::uint16_t kSingleTreeTile = 384;
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    auto isTreeTile = [&](int x, int y) -> bool {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        const std::uint16_t v =
            content.map.tiles[std::size_t(y) * w + x];
        return (v >= 61 && v <= 63) || v == kSingleTreeTile;
    };

    // Верх/середина/низ леса определяются соседями по вертикали:
    // 61 — макушка (сверху нет леса), 62 — середина, 63 — низ (снизу нет леса).
    auto refreshTreeEdge = [&](int x, int y) {
        if (!isTreeTile(x, y)) return;
        const bool up = isTreeTile(x, y - 1);
        const bool down = isTreeTile(x, y + 1);
        std::uint16_t nextTile = kSingleTreeTile;
        if (up && down) nextTile = 62;
        else if (!up && down) nextTile = 61;
        else if (up && !down) nextTile = 63;
        content.map.tiles[std::size_t(y) * w + x] = nextTile;
    };

    for (const br::FelledTree& t : sim.felledTrees) {
        if (t.x < 0 || t.y < 0 || t.x >= w || t.y >= h) continue;
        const std::size_t idx =
            std::size_t(t.y) * std::size_t(w) + std::size_t(t.x);
        content.map.tiles[idx] = 6;   // пень
        if (!sim.grid.blocked.empty() && idx < sim.grid.blocked.size())
            sim.grid.blocked[idx] = 0;

        // В подземелье тайлы 61..63 — элементы стен/дверей, кромки леса не строим.
        if (!content.levelFile.underground()) {
            refreshTreeEdge(t.x, t.y - 1);
            refreshTreeEdge(t.x, t.y + 1);
        }
    }
    sim.felledTrees.clear();
}

void applyBuiltTiles(br::SimState& sim, br::Content& content) {
    if (sim.builtTiles.empty()) return;
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    for (const br::BuiltTile& t : sim.builtTiles) {
        if (t.x < 0 || t.y < 0 || t.x >= w || t.y >= h) continue;
        const std::size_t idx =
            std::size_t(t.y) * std::size_t(w) + std::size_t(t.x);
        content.map.tiles[idx] = std::uint16_t(t.tile);
        if (t.block && !sim.grid.blocked.empty() &&
            idx < sim.grid.blocked.size())
            sim.grid.blocked[idx] = 1;
    }
    sim.builtTiles.clear();
}

void applyRazedWalls(br::SimState& sim, br::Content& content) {
    if (sim.razedWalls.empty()) return;
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    for (const br::RazedWall& rw : sim.razedWalls) {
        if (rw.x < 0 || rw.y < 0 || rw.x >= w || rw.y >= h) continue;
        const std::size_t idx =
            std::size_t(rw.y) * std::size_t(w) + std::size_t(rw.x);
        const std::vector<int>& walls = content.tileRoles.wall;
        if (std::find(walls.begin(), walls.end(),
                      int(content.map.tiles[idx])) != walls.end())
            content.map.tiles[idx] = 1;
        if (!sim.grid.blocked.empty() && idx < sim.grid.blocked.size())
            sim.grid.blocked[idx] = 0;
    }
    sim.razedWalls.clear();
}

void applyNewBuildings(br::SimState& sim, br::Content& content) {
    if (sim.newBuildings.empty()) return;
    for (const br::NewBuilding& nb : sim.newBuildings) {
        const br::BuildingInfo* bi = content.rules.building(nb.type);
        if (!bi) continue;
        int tile = bi->tile;
        if (nb.stage == 0) {
            // Стадия 0: сложенные стройматериалы (79 — 3x3, 108 — 2x2).
            tile = (nb.size >= 3) ? 79 : 108;
        } else if (nb.stage > 0) {
            // Стадия 1: недостроенная коробка этого здания.
            if (bi->buildTile >= 0) {
                tile = bi->buildTile;
            } else if (bi->tile >= 86 && bi->tile <= 91) {
                tile = bi->tile - 6;
            } else if (bi->tile == 92) {
                tile = 85;
            } else if (bi->tile >= 101 && bi->tile <= 106) {
                tile = bi->tile - 7;
            } else if (bi->tile == 110 || bi->tile == 112) {
                tile = bi->tile - 1;
            } else {
                tile = (nb.size >= 3) ? 79 : 108;
            }
        }
        br::placeBuildingTiles(content.map, tile, nb.size, nb.cx, nb.cy);
    }
    content.buildings = br::collectBuildings(content.map, &content.buildingMask);
    sim.newBuildings.clear();
}

void applyDestroyedBuildings(br::SimState& sim, br::Content& content) {
    if (sim.razedBuildings.empty()) return;
    // Оригинальный DESTRY: 17 — центр, 18..25 — кольцо по часовой
    // (WLIH.A80: 17, влево, вверх, вправо, вправо, вниз, вниз, влево, влево).
    static const std::uint8_t ruins3[3][3] = {
        {19, 20, 21},
        {18, 17, 22},
        {25, 24, 23},
    };
    for (const br::BuildingState& b : sim.razedBuildings) {
        if (b.canceled) {
            const int lo = -1;
            const int hi = (b.size >= 3) ? 1 : 0;
            for (int dy = lo; dy <= hi; ++dy) {
                for (int dx = lo; dx <= hi; ++dx) {
                    const int x = b.cx + dx;
                    const int y = b.cy + dy;
                    if (x < 0 || y < 0 || x >= content.map.width ||
                        y >= content.map.height)
                        continue;
                    content.map.tiles[std::size_t(y) * content.map.width +
                                      std::size_t(x)] = 1;
                    if (sim.grid.width > 0) {
                        const int gi = y * sim.grid.width + x;
                        if (gi >= 0 &&
                            std::size_t(gi) < sim.grid.blocked.size())
                            sim.grid.blocked[std::size_t(gi)] = 0;
                    }
                }
            }
            continue;
        }
        if (b.size >= 3) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = b.cx + dx;
                    const int y = b.cy + dy;
                    if (x < 0 || y < 0 || x >= content.map.width ||
                        y >= content.map.height)
                        continue;
                    content.map.tiles[std::size_t(y) * content.map.width +
                                      std::size_t(x)] =
                        ruins3[dy + 1][dx + 1];
                }
            }
        } else {
            // 2×2: правый нижний угол — 23, левый нижний — 25,
            // левый верхний — 19, правый верхний — 21.
            static const std::uint8_t ruins2[2][2] = {
                {19, 21},
                {25, 23},
            };
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const int x = b.cx - 1 + dx;
                    const int y = b.cy - 1 + dy;
                    if (x < 0 || y < 0 || x >= content.map.width ||
                        y >= content.map.height)
                        continue;
                    content.map.tiles[std::size_t(y) * content.map.width +
                                      std::size_t(x)] = ruins2[dy][dx];
                }
            }
        }
    }
    sim.razedBuildings.clear();
    content.buildings =
        br::collectBuildings(content.map, &content.buildingMask);
    // Разрушенное здание/шахта больше не блокирует клетки.
    sim.grid = br::makePathGrid(content.map, content.terrain);
    // Пересборка по тайлам не должна разблокировать живые здания, чьи
    // клетки ещё не записаны в карту (например, только что построенные).
    for (const br::BuildingState& b : sim.buildings) {
        if (!b.alive) continue;
        const int lo = -1;
        const int hi = (b.size >= 3) ? 1 : 0;
        for (int dy = lo; dy <= hi; ++dy)
            for (int dx = lo; dx <= hi; ++dx) {
                const int gx = b.cx + dx;
                const int gy = b.cy + dy;
                if (gx >= 0 && gy >= 0 && gx < sim.grid.width &&
                    gy < sim.grid.height)
                    sim.grid.blocked[std::size_t(gy) *
                                         std::size_t(sim.grid.width) +
                                     std::size_t(gx)] = 1;
            }
    }
}

}  // namespace br
