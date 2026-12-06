// render/world_view — отрисовка мира: реализация.
//
// Подробное описание — в render/world_view.h.
//
// Зависимости: game/camera.h, core и render.
#include "render/world_view.h"

#include <algorithm>

#include "core/terrain.h"
#include "core/tileset.h"
#include "core/units.h"
#include "core/path.h"
#include "render/scene.h"

// Отладка: рамка клетки под каждым юнитом.
bool gDebugCells = false;

namespace {

// Элемент слоя объектов (здание или юнит) для сортировки снизу вверх.
struct Item {
    float bottom;    // нижняя граница в пикселях мира
    int kind;        // 0 — здание, 1 — юнит
    std::size_t index;
};

// Переиспользуемый буфер сортировки: drawScene вызывается каждый кадр,
// а items раньше выделялся заново на каждом кадре.
thread_local std::vector<Item> items;

}  // namespace

// Применяет построенные здания: пишет тайлы в карту и пересобирает блоки.
//
// Логика: симуляция только сообщает, что здание готово (newBuildings);
// карта и готовые блоки — достояние игры, поэтому обновление здесь.
//
// Вход: sim — состояние; content — данные (карта меняется).
// Ставит пни на месте срубленных деревьев. Описание — в world_view.h.
void applyFelledTrees(br::SimState& sim, br::Content& content) {
    if (sim.felledTrees.empty()) return;

    const int w = int(content.map.width);
    const int h = int(content.map.height);
    auto isTreeTile = [&](int x, int y) -> bool {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        const int v = int(content.map.tiles[std::size_t(y) * w + x] & 0x7F);
        return v >= 61 && v <= 63;
    };

    // Верх/середина/низ леса определяются соседями по вертикали:
    // 61 — макушка (сверху нет леса), 62 — середина, 63 — низ (снизу нет леса).
    auto refreshTreeEdge = [&](int x, int y) {
        if (!isTreeTile(x, y)) return;
        const bool up = isTreeTile(x, y - 1);
        const bool down = isTreeTile(x, y + 1);
        std::uint8_t nextTile = 61;
        if (up && down) nextTile = 62;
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
        content.map.tiles[idx] = std::uint8_t(t.tile & 0x7F);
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
        if ((content.map.tiles[idx] & 0x7F) == 66)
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


// Рисует рамку установки (отладка). Описание — в world_view.h.
void drawPlacementFrame(SDL_Renderer* ren, const Camera& cam,
                        const br::MapData& map, int cx, int cy, int size,
                        bool ok) {
    const float scale = float(cam.zoom) * float(br::Tileset::kTileSide);
    const int half = size >= 2 ? 1 : 0;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    for (int dy = -half; dy <= half; ++dy)
        for (int dx = -half; dx <= half; ++dx) {
            if (size == 2 && (dx > 0 || dy > 0)) continue;
            const float wx = float((cx + dx) * br::Tileset::kTileSide);
            const float wy = float((cy + dy) * br::Tileset::kTileSide);
            const SDL_FRect cell{cam.worldToScreenX(wx, map),
                                 cam.worldToScreenY(wy, map), scale, scale};
            if (ok) {
                SDL_SetRenderDrawColor(ren, 80, 220, 110, 110);
                SDL_RenderFillRect(ren, &cell);
                SDL_SetRenderDrawColor(ren, 150, 255, 170, 255);
            } else {
                SDL_SetRenderDrawColor(ren, 220, 70, 70, 110);
                SDL_RenderFillRect(ren, &cell);
                SDL_SetRenderDrawColor(ren, 255, 120, 120, 255);
            }
            // Рамка в 2 пикселя, чтобы её было видно на любом фоне.
            SDL_RenderRect(ren, &cell);
            const SDL_FRect inner{cell.x + 1.0f, cell.y + 1.0f, cell.w - 2.0f,
                                  cell.h - 2.0f};
            SDL_RenderRect(ren, &inner);
        }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void drawTargetOutline(SDL_Renderer* ren, const Camera& cam,
                       const br::MapData& map, int cx, int cy, int size,
                       bool hostile) {
    const float scale = float(cam.zoom) * float(br::Tileset::kTileSide);

    // Для 1x1 — сама клетка (cx, cy); для 2x2 и 3x3 верхний левый угол — (cx-1, cy-1).
    const int x0 = (size >= 2) ? (cx - 1) : cx;
    const int y0 = (size >= 2) ? (cy - 1) : cy;
    const float bw = float(size) * scale;
    const float bh = float(size) * scale;

    const SDL_FRect box{cam.worldToScreenX(float(x0 * br::Tileset::kTileSide), map),
                        cam.worldToScreenY(float(y0 * br::Tileset::kTileSide), map), bw, bh};

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    if (hostile) {
        SDL_SetRenderDrawColor(ren, 230, 60, 60, 45);
        SDL_RenderFillRect(ren, &box);
        SDL_SetRenderDrawColor(ren, 255, 95, 95, 255);
    } else {
        SDL_SetRenderDrawColor(ren, 80, 230, 110, 45);
        SDL_RenderFillRect(ren, &box);
        SDL_SetRenderDrawColor(ren, 130, 255, 150, 255);
    }

    // Единый внешний и внутренний контур (толщина 2 пикселя).
    SDL_RenderRect(ren, &box);
    const SDL_FRect inner{box.x + 1.0f, box.y + 1.0f, box.w - 2.0f,
                          box.h - 2.0f};
    SDL_RenderRect(ren, &inner);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void drawCornerSelection(SDL_Renderer* ren, float x, float y, float w,
                         float h, SDL_Color color) {
    const float len = std::max(4.0f, std::min(w, h) * 0.28f);
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    const SDL_FRect tlH{x, y, len, 2.0f};
    const SDL_FRect tlV{x, y, 2.0f, len};
    const SDL_FRect trH{x + w - len, y, len, 2.0f};
    const SDL_FRect trV{x + w - 2.0f, y, 2.0f, len};
    const SDL_FRect blH{x, y + h - 2.0f, len, 2.0f};
    const SDL_FRect blV{x, y + h - len, 2.0f, len};
    const SDL_FRect brH{x + w - len, y + h - 2.0f, len, 2.0f};
    const SDL_FRect brV{x + w - 2.0f, y + h - len, 2.0f, len};
    SDL_RenderFillRect(ren, &tlH);
    SDL_RenderFillRect(ren, &tlV);
    SDL_RenderFillRect(ren, &trH);
    SDL_RenderFillRect(ren, &trV);
    SDL_RenderFillRect(ren, &blH);
    SDL_RenderFillRect(ren, &blV);
    SDL_RenderFillRect(ren, &brH);
    SDL_RenderFillRect(ren, &brV);
}

// Пунктирные уголки — «мягкое» наведение, чтобы не путать с выделением.
void drawDashedCornerSelection(SDL_Renderer* ren, float x, float y, float w,
                               float h, float len, float thickness,
                               SDL_Color color) {
    if (len <= 0.0f || thickness <= 0.0f) return;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    const float dash = std::max(3.0f, thickness * 2.0f);
    const float gap = std::max(2.0f, thickness);
    auto dashesH = [&](float sx, float sy) {
        for (float t = 0.0f; t < len; t += dash + gap) {
            const float d = std::min(dash, len - t);
            const SDL_FRect r{sx + t, sy, d, thickness};
            SDL_RenderFillRect(ren, &r);
        }
    };
    auto dashesV = [&](float sx, float sy) {
        for (float t = 0.0f; t < len; t += dash + gap) {
            const float d = std::min(dash, len - t);
            const SDL_FRect r{sx, sy + t, thickness, d};
            SDL_RenderFillRect(ren, &r);
        }
    };
    dashesH(x, y);
    dashesV(x, y);
    dashesH(x + w - len, y);
    dashesV(x + w - thickness, y);
    dashesH(x, y + h - thickness);
    dashesV(x, y + h - len);
    dashesH(x + w - len, y + h - thickness);
    dashesV(x + w - thickness, y + h - len);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

SDL_Color healthGradientColor(float ratio) {
    ratio = SDL_clamp(ratio, 0.0f, 1.0f);
    auto mix = [](SDL_Color a, SDL_Color b, float t) {
        return SDL_Color{
            Uint8(float(a.r) + (float(b.r) - float(a.r)) * t),
            Uint8(float(a.g) + (float(b.g) - float(a.g)) * t),
            Uint8(float(a.b) + (float(b.b) - float(a.b)) * t), 255};
    };
    const SDL_Color red{220, 55, 55, 255};
    const SDL_Color yellow{230, 200, 40, 255};
    const SDL_Color green{60, 200, 60, 255};
    if (ratio < 0.4f) return mix(red, yellow, ratio / 0.4f);
    if (ratio < 0.9f) return mix(yellow, green, (ratio - 0.4f) / 0.5f);
    return green;
}

void drawUnitStanceBadge(SDL_Renderer* ren, float px, float py, float scale,
                         br::UnitStance stance, float offsetX = 0.0f) {
    if (stance == br::UnitStance::Normal) return;
    const float sz = std::clamp(scale * 0.24f, 7.0f, 12.0f);
    const float bx = px + 1.0f + offsetX;
    const float by = py + scale - sz + 1.0f;
    const SDL_FRect bg{bx, by, sz, sz};

    SDL_SetRenderDrawColor(ren, 16, 20, 28, 235);
    SDL_RenderFillRect(ren, &bg);

    if (stance == br::UnitStance::MoveOnly) {
        SDL_SetRenderDrawColor(ren, 70, 210, 255, 255);
        SDL_RenderRect(ren, &bg);
        const float midY = by + sz * 0.5f;
        SDL_RenderLine(ren, bx + 2.0f, midY, bx + sz - 3.0f, midY);
        SDL_RenderLine(ren, bx + sz - 4.0f, midY - 2.0f, bx + sz - 2.0f,
                       midY);
        SDL_RenderLine(ren, bx + sz - 4.0f, midY + 2.0f, bx + sz - 2.0f,
                       midY);
    } else if (stance == br::UnitStance::Hold) {
        SDL_SetRenderDrawColor(ren, 255, 200, 65, 255);
        SDL_RenderRect(ren, &bg);
        const SDL_FRect shield{bx + 2.0f, by + 2.0f, sz - 4.0f,
                               sz - 4.0f};
        SDL_RenderFillRect(ren, &shield);
    }
}

void drawHoverOutline(SDL_Renderer* ren, const Camera& cam,                      const br::MapData& map, int cx, int cy, int size,
                      SDL_Color color) {
    const float scale = float(cam.zoom) * float(br::Tileset::kTileSide);

    const int x0 = (size >= 2) ? (cx - 1) : cx;
    const int y0 = (size >= 2) ? (cy - 1) : cy;
    const float bw = float(size) * scale;
    const float bh = float(size) * scale;

    const SDL_FRect box{cam.worldToScreenX(float(x0 * br::Tileset::kTileSide), map),
                        cam.worldToScreenY(float(y0 * br::Tileset::kTileSide), map), bw, bh};

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    SDL_RenderRect(ren, &box);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

// Рисует предпросмотр стройки: полупрозрачные клетки будущего здания —
// бледно-зелёные, где строить можно, и бледно-красные, где нельзя, плюс
// рамку (сплошную или пунктирную).
//
// Вход: ren; preview — что и где строим; cam, map — для перевода клеток в
// экранные координаты (как в drawScene).
void drawBuildPreview(SDL_Renderer* ren, const BuildPreview& preview,
                      const Camera& cam, const br::MapData& map) {
    if (preview.type < 0) return;
    const float scale = float(cam.zoom) * float(br::Tileset::kTileSide);

    const int half = preview.size / 2;
    for (int dy = -half; dy <= half; ++dy)
        for (int dx = -half; dx <= half; ++dx) {
            // Блок 2x2 занимает клетки левее и выше центра.
            if (preview.size == 2 && (dx > 0 || dy > 0)) continue;
            const int cx = preview.cx + dx;
            const int cy = preview.cy + dy;
            if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) continue;
            const float px = cam.worldToScreenX(float(cx * br::Tileset::kTileSide), map);
            const float py = cam.worldToScreenY(float(cy * br::Tileset::kTileSide), map);
            SDL_FRect cell{px, py, scale, scale};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            if (preview.ok)
                SDL_SetRenderDrawColor(ren, 80, 200, 90, 90);
            else
                SDL_SetRenderDrawColor(ren, 210, 70, 70, 90);
            SDL_RenderFillRect(ren, &cell);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

    const float bx = cam.worldToScreenX(float((preview.cx - 1) * br::Tileset::kTileSide), map);
    const float by = cam.worldToScreenY(float((preview.cy - 1) * br::Tileset::kTileSide), map);
    const float bw = (preview.size == 2 ? 2.0f : 3.0f) * scale;
    const SDL_FRect box{bx, by, bw, bw};
    if (preview.ok) {
        SDL_SetRenderDrawColor(ren, 120, 255, 120, 255);
        SDL_RenderRect(ren, &box);
    } else {
        SDL_SetRenderDrawColor(ren, 255, 120, 120, 255);
        for (float x = bx; x < bx + bw; x += 8.0f) {
            const SDL_FRect top{x, by, 4.0f, 1.0f};
            const SDL_FRect bot{x, by + bw - 1.0f, 4.0f, 1.0f};
            SDL_RenderFillRect(ren, &top);
            SDL_RenderFillRect(ren, &bot);
        }
        for (float y = by; y < by + bw; y += 8.0f) {
            const SDL_FRect left{bx, y, 1.0f, 4.0f};
            const SDL_FRect right{bx + bw - 1.0f, y, 1.0f, 4.0f};
            SDL_RenderFillRect(ren, &left);
            SDL_RenderFillRect(ren, &right);
        }
    }
}

void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const br::SimState& sim, const std::vector<int>& selection,
               const Camera& cam,
               int waterPhase, int ticks, const br::Rules& rules,
               br::CorpseAtlas* corpseAtlas, const br::CorpseTable& corpseTable,
               const br::FogState* fog, bool fogEnabled,
               const std::vector<br::BuildingBlock>& blocks,
               const std::vector<char>& buildingMask,
               const br::BuildingFrames& buildingFrames,
               br::FontAtlas* hudFont, br::EffectAtlas* effectAtlas,
               const br::EffectsData* effects,
               const std::vector<int>* unitGroups,
               int selectedBuilding,
               bool showUnitStanceBadges,
               bool showUnselectedStanceBadges,
               int hoveredUnitId, int hoveredBuildingId) {
    SDL_SetRenderDrawColor(ren, 12, 12, 18, 255);
    SDL_RenderClear(ren);

    const int tilePx = br::Tileset::kTileSide;
    const float scale = float(cam.zoom) * float(tilePx);

    // Если карта меньше окна — центрируем её; иначе прижимаем к левому краю.
    const float worldW = float(map.width) * scale;
    const float worldH = float(map.height) * scale;
    const float offX = worldW < kWidth ? (kWidth - worldW) / 2.0f : 0.0f;
    const float offY = worldH < kHeight ? (kHeight - worldH) / 2.0f : 0.0f;

    // Слой 1: фон. Клетки, занятые зданиями, пропускаем — их рисует слой
    // объектов. Маска и блоки приходят готовыми из content (собраны один
    // раз при загрузке), поэтому на каждый кадр карту не сканируем.

    for (std::uint16_t cy = 0; cy < map.height; ++cy) {
        const float dy = float(cy) * scale - cam.y + offY;
        if (dy > kHeight || dy + scale < 0) continue;
        for (std::uint16_t cx = 0; cx < map.width; ++cx) {
            const bool underBuilding =
                buildingMask[std::size_t(cy) * map.width + cx] != 0;
            // В цветном атласе у зданий прозрачный фон: под ними нужна
            // земля, иначе сквозь окна будет чёрная дыра.
            if (underBuilding && !atlas.fromPng()) continue;
            const float dx = float(cx) * scale - cam.x + offX;
            if (dx > kWidth || dx + scale < 0) continue;
            const SDL_FRect dst{dx, dy, scale, scale};
            // Вода анимируется: базовые тайлы 56..60 заменяются кадрами.
            const int t = underBuilding ? 1 : br::terrainAnimatedTile(
                br::resolveTile(map, cx, cy), waterPhase);
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }

    // Слой 2: сначала здания, затем юниты (отсортированные по Y),
    // чтобы юниты всегда выводились поверх крыш зданий (у 3x3 конёк
    // выступает на 4 px вверх за пределы блока).
    const br::View view{cam.x, cam.y, cam.zoom, offX, offY};
    for (const br::BuildingBlock& b : blocks) {
        br::drawBuilding(ren, map, atlas, buildingFrames, b, view, waterPhase);
    }

    // Выделенное здание: золотистая рамка вокруг блока и полоска прочности.
    if (selectedBuilding >= 0) {
        for (const br::BuildingState& b : sim.buildings) {
            if (!b.alive || b.id != selectedBuilding) continue;
            if (fog && fogEnabled && !br::fogSeen(*fog, b.cx, b.cy)) break;

            const float bx = float(b.cx - 1) * scale - cam.x + offX;
            const float by = float(b.cy - 1) * scale - cam.y + offY;
            const float bw = (b.size == 2 ? 2.0f : 3.0f) * scale;
            const float bh = bw;

            if (bx + bw >= 0 && by + bh >= 0 && bx <= kWidth && by <= kHeight) {
                const SDL_FRect mark{bx - 1.0f, by - 1.0f, bw + 2.0f, bh + 2.0f};
                drawCornerSelection(ren, mark.x, mark.y, mark.w, mark.h,
                                    SDL_Color{255, 230, 60, 255});

                const br::BuildingInfo* bi = rules.building(b.type);
                const int maxHp = (bi && bi->health > 0) ? bi->health : 0;
                const float barW = bw * 0.9f;
                const float barX = bx + bw * 0.05f;
                float curBarY = by - 7.0f;

                // Полоска прогресса стройки или найма (если активны) — прямо над рамкой.
                float progRatio = -1.0f;
                SDL_Color progColor{80, 190, 255, 255};
                if (b.buildProgress > 0) {
                    const int totalBuild =
                        ((bi && bi->buildTicks > 0) ? bi->buildTicks : 100) *
                        br::kBuildTimeScale;
                    progRatio = std::clamp(
                        1.0f - float(b.buildProgress) / float(totalBuild),
                        0.0f, 1.0f);
                    progColor = SDL_Color{240, 180, 50, 255};
                } else if (b.produceType >= 0) {
                    const br::UnitStats* ust = rules.unit(b.produceType);
                    const int totalHire =
                        (ust && ust->hireTicks > 0) ? ust->hireTicks : 100;
                    progRatio = std::clamp(
                        1.0f - float(b.produceTicksLeft) / float(totalHire),
                        0.0f, 1.0f);
                    progColor = SDL_Color{80, 190, 255, 255};
                }

                if (progRatio >= 0.0f) {
                    const SDL_FRect pBack{barX, curBarY, barW, 4.0f};
                    SDL_SetRenderDrawColor(ren, 20, 20, 20, 230);
                    SDL_RenderFillRect(ren, &pBack);

                    float pFillW = barW * progRatio;
                    if (pFillW < 1.0f && progRatio > 0.0f) pFillW = 1.0f;
                    const SDL_FRect pFill{barX, curBarY, pFillW, 4.0f};
                    SDL_SetRenderDrawColor(ren, progColor.r, progColor.g,
                                           progColor.b, 255);
                    SDL_RenderFillRect(ren, &pFill);
                    curBarY -= 6.0f;
                }

                if (maxHp > 0) {
                    const float ratio =
                        std::clamp(float(b.hp) / float(maxHp), 0.0f, 1.0f);
                    const SDL_FRect back{barX, curBarY, barW, 5.0f};
                    SDL_SetRenderDrawColor(ren, 20, 20, 20, 230);
                    SDL_RenderFillRect(ren, &back);

                    float fillW = barW * ratio;
                    if (fillW < 1.0f && b.hp > 0) fillW = 1.0f;
                    const SDL_FRect fill{barX, curBarY, fillW, 5.0f};
                    const SDL_Color hpCol = healthGradientColor(ratio);
                    SDL_SetRenderDrawColor(ren, hpCol.r, hpCol.g, hpCol.b,
                                           255);
                    SDL_RenderFillRect(ren, &fill);
                }
            }
            break;
        }
    }

    // Наведение на здание: пунктирные уголки, если оно не выделено.
    if (hoveredBuildingId >= 0 && hoveredBuildingId != selectedBuilding) {
        for (const br::BuildingState& b : sim.buildings) {
            if (!b.alive || b.id != hoveredBuildingId) continue;
            if (fog && fogEnabled && !br::fogSeen(*fog, b.cx, b.cy)) break;
            const float bx = float(b.cx - 1) * scale - cam.x + offX;
            const float by = float(b.cy - 1) * scale - cam.y + offY;
            const float bw = (b.size == 2 ? 2.0f : 3.0f) * scale;
            const float bh = bw;
            if (bx + bw >= 0 && by + bh >= 0 && bx <= kWidth && by <= kHeight)
                drawDashedCornerSelection(
                    ren, bx - 1.0f, by - 1.0f, bw + 2.0f, bh + 2.0f,
                    std::max(8.0f, bw * 0.22f), 2.0f,
                    SDL_Color{235, 235, 235, 210});
            break;
        }
    }

    items.clear();
    items.reserve(sim.units.size());
    for (std::size_t i = 0; i < sim.units.size(); ++i) {
        const float bottom = float(sim.units[i].y) / float(br::kSubPixel) *
                             float(cam.zoom);
        items.push_back({bottom, 1, i});
    }
    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b) { return a.bottom < b.bottom; });

    for (const Item& it : items) {
        const br::UnitState& u = sim.units[it.index];
        // Враг в неразведанной/невидимой клетке не рисуется.
        if (fog && fogEnabled && u.alive && u.owner != sim.playerSide &&
            !br::fogVisible(*fog, u.x / br::kCellUnits,
                            u.y / br::kCellUnits))
            continue;
        // Позиция в 1/256 пикселя -> пиксели мира -> экран.
        // Рабочий внутри шахты: в оригинале он исчезает с карты (ZZ7->ZZ57).
        // Проверка стоит до заливки «бумаги», иначе белый квадрат юнита
        // закрывал бы центральный тайл рудника.
        if (u.inside) continue;

        const float wx = float(u.x) / float(br::kSubPixel);
        const float wy = float(u.y) / float(br::kSubPixel);
        const float unitScale = float(cam.zoom);
        const float px = wx * unitScale - cam.x + offX - scale / 2.0f;
        const float py = wy * unitScale - cam.y + offY - scale / 2.0f;
        if (px + scale < 0 || py + scale < 0 || px > kWidth || py > kHeight) continue;

        // Палитра стороны: бумага (фон клетки) и чернила (тело).
        const br::SidePalette& pal = catalog.paletteOf(u.owner);
        // Ячейка атласа 24×24 при клетке 16: крупные юниты выходят за
        // клетку, обычные стоят на её нижней границе. Держим низ по клетке.
        const float uh = scale * float(br::UnitAtlas::kCell) /
                         float(br::Tileset::kTileSide);
        const SDL_FRect dst{px - (uh - scale) / 2.0f, py + scale - uh, uh, uh};

        // Фон клетки юнита — «бумага» из палитры стороны. Для внешних
        // спрайтов фон не заливаем: у них свои цвета и прозрачность.
        const bool ext = units.isExternal(u.type);
        if (!ext) {
            const SDL_FRect paperRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, Uint8((pal.paper >> 16) & 0xFF),
                                   Uint8((pal.paper >> 8) & 0xFF),
                                   Uint8(pal.paper & 0xFF), 255);
            SDL_RenderFillRect(ren, &paperRect);
        }

        // Тело юнита — «чернила»: белая текстура, окрашенная в цвет палитры.
        // Внешний спрайт рисуем как есть, встроенный — в цвете чернил.

        const bool corpse = !u.alive;

        // Труп рисуется отдельным спрайтом и проходит фазы гниения:
        // вид лежит в u.corpseView. Обычный труп — 16x16 в клетку,
        // катапульта — 24x24, на полторы клетки.
        if (corpse && corpseAtlas && corpseAtlas->texture() && u.corpseView >= 0) {
            SDL_Texture* ctex = corpseAtlas->textureFor(corpseTable, u.corpseView);
            if (!ctex) continue;
            const bool big = corpseAtlas->isBig(corpseTable, u.corpseView);
            const SDL_FRect csrc =
                corpseAtlas->srcRect(corpseTable, u.corpseView);
            const float cw = big ? scale * 1.5f : scale;
            const float ch = cw;
            const SDL_FRect cdst{px + (scale - cw) * 0.5f, py + scale - ch,
                                 cw, ch};
            if (!corpseAtlas->fromPngFor(corpseTable, u.corpseView))
                SDL_SetTextureColorMod(ctex, 150, 140, 120);
            SDL_RenderTexture(ren, ctex, &csrc, &cdst);
            if (!corpseAtlas->fromPngFor(corpseTable, u.corpseView))
                SDL_SetTextureColorMod(ctex, 255, 255, 255);
            continue;
        }

        if (corpse) {
            // Запасной путь: тёмный спрайт юнита, если атласа нет.
            SDL_SetTextureColorMod(units.texture(), 110, 110, 110);
        } else if (ext) {
            SDL_SetTextureColorMod(units.texture(u.owner), 255, 255, 255);
        } else {
            SDL_SetTextureColorMod(units.texture(u.owner), Uint8((pal.ink >> 16) & 0xFF),
                                   Uint8((pal.ink >> 8) & 0xFF),
                                   Uint8(pal.ink & 0xFF));
        }
        // Кадр выбирается по каталогу: направление 0, шаг зависит от типа
        // и от счётчика тиков.
        const br::UnitSprite* desc = catalog.byId(u.type);
        // Кадр удара показываем только на замахе: если держать его всё время
    // боя, юнит «замирает» и анимации не видно.
    const bool attacking = (u.attackPhase == 1);
        // Стоящий юнит не переступает: в оригинале поза стоя статична,
        // шаг анимации меняется только в движении.
        // Анимация шагов идёт и в бою, и при рубке: иначе между ударами
        // спрайт замирает на одном кадре.
        int step = 0;
        if (desc && desc->steps > 0) {
            if (u.action == br::UnitAction::Move) {
                // Кадры шага по таймеру симуляции: при 3-4 px/тик
                // привязка к координате заставляла ноги залипать.
                const int period =
                    desc->stepTicks > 0 ? desc->stepTicks : 4;
                step = (sim.tick / period) % desc->steps;
            } else if ((u.action == br::UnitAction::Attack ||
                        u.action == br::UnitAction::Harvest) &&
                       desc->stepTicks > 0) {
                step = (ticks / desc->stepTicks) % desc->steps;
            }
        }
        int spriteDir = u.direction;
        // У спрайтов демона направления развёрнуты на 180°.
        if (u.type == 7 || u.type == 16)
            spriteDir = (spriteDir + 4) & 7;
        const int frame = desc
            ? br::unitFrameIndex(*desc, spriteDir, step, attacking)
            : 0;
        const SDL_FRect src = units.srcRect(u.type, frame);
        SDL_RenderTexture(ren, units.texture(u.owner), &src, &dst);
        if (corpse) continue;   // у трупа нет полоски здоровья и рамки

        // Полоска здоровья: у всех выделенных (даже целых) и у раненых.
        // Раньше её видел только «главный» юнит группы — остальные раненые
        // тоже должны показывать здоровье.
        const bool picked =
            std::find(selection.begin(), selection.end(), u.id) != selection.end();
        if (const br::UnitStats* st = rules.unit(u.type)) {
            const bool wounded = st->health > 0 && u.hp < st->health;
            if (wounded || picked) {
                const float ratio = st->health > 0
                                        ? float(u.hp) / float(st->health)
                                        : 0.0f;
                const float barW = scale * 0.9f;
                const float barX = px + scale * 0.05f;
                const float barY = py - 5.0f;
                const SDL_FRect back{barX, barY, barW, 4.0f};
                SDL_SetRenderDrawColor(ren, 20, 20, 20, 230);
                SDL_RenderFillRect(ren, &back);

                float fillW = barW * ratio;
                if (fillW < 1.0f && u.hp > 0) fillW = 1.0f;
                const SDL_FRect fill{barX, barY, fillW, 4.0f};
                const SDL_Color hc = healthGradientColor(ratio);
                SDL_SetRenderDrawColor(ren, hc.r, hc.g, hc.b, 255);
                SDL_RenderFillRect(ren, &fill);

                if (st->mana > 0) {
                    const float mR = SDL_clamp(
                        float(u.mana) / float(st->mana), 0.0f, 1.0f);
                    const SDL_FRect mBack{barX, barY - 4.0f, barW, 3.0f};
                    SDL_SetRenderDrawColor(ren, 10, 16, 32, 230);
                    SDL_RenderFillRect(ren, &mBack);
                    const SDL_FRect mFill{barX, barY - 4.0f,
                                          barW * mR, 3.0f};
                    SDL_SetRenderDrawColor(ren, 80, 200, 255, 255);
                    SDL_RenderFillRect(ren, &mFill);
                }
            }
        }

        // Выделение: жёлтая рамка вокруг клетки юнита.
        const bool selected =
            std::find(selection.begin(), selection.end(), u.id) != selection.end();
        if (selected) {
            SDL_Color markColor{255, 230, 60, 255};
            if (u.stance == br::UnitStance::MoveOnly)
                markColor = SDL_Color{70, 210, 255, 255};
            else if (u.action == br::UnitAction::Attack ||
                     u.targetId >= 0 || u.targetBuildingId >= 0)
                markColor = SDL_Color{255, 130, 20, 255};
            drawCornerSelection(ren, px - 1.0f, py - 1.0f,
                                scale + 2.0f, scale + 2.0f, markColor);
        }
        if (u.id == hoveredUnitId && !selected)
            drawDashedCornerSelection(ren, px - 1.0f, py - 1.0f,
                                      scale + 2.0f, scale + 2.0f,
                                      std::max(4.0f, scale * 0.28f), 2.0f,
                                      SDL_Color{235, 235, 235, 210});

        float stanceOffsetX = 0.0f;
        // Номер контрольной группы — в левом нижнем углу спрайта, поверх
        // него. Рисуется для всех юнитов группы, а не только выделенных:
        // иначе в бою номер виден лишь у выбранных.
        const int group =
            (unitGroups && u.id >= 0 && std::size_t(u.id) < unitGroups->size())
                ? (*unitGroups)[std::size_t(u.id)]
                : 0;
        if (hudFont && group > 0) {
            const std::string digit = std::to_string(group % 10);
            const int tw = hudFont->textWidth(digit, 1);
            const SDL_FRect badge{px - 1.0f, py + scale - 10.0f,
                                  float(tw + 3), 11.0f};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 170);
            SDL_RenderFillRect(ren, &badge);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            hudFont->draw(ren, px + 1.0f, py + scale - 10.0f, 1, digit,
                          SDL_Color{255, 230, 60, 255});
            stanceOffsetX = badge.w + 1.0f;
        }

        if (showUnitStanceBadges && u.owner == sim.playerSide &&
            (selected || showUnselectedStanceBadges)) {
            drawUnitStanceBadge(ren, px, py, scale, u.stance,
                                stanceOffsetX);
        }

        if (gDebugCells) {
            // Рамка самой клетки: по ней видно, совпадает ли спрайт с клеткой.
            const SDL_FRect cellRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 0, 0, 255);
            SDL_RenderRect(ren, &cellRect);
        }
    }
    SDL_SetTextureColorMod(units.texture(), 255, 255, 255);

    // Путевые точки первого выделенного юнита: линии и маркеры 1, 2, 3...
    if (hudFont && !selection.empty()) {
        const br::UnitState* lead = nullptr;
        for (int id : selection) {
            const br::UnitState* cand = sim.findUnit(id);
            if (cand && cand->alive && cand->owner == sim.playerSide &&
                (!cand->waypoints.empty() ||
                 (cand->action == br::UnitAction::Move &&
                  cand->targetX >= 0 && cand->targetY >= 0))) {
                lead = cand;
                break;
            }
        }
        if (lead && !lead->waypoints.empty()) {
            std::vector<std::pair<int, int>> pts;
            if (lead->action == br::UnitAction::Move &&
                lead->targetX >= 0 && lead->targetY >= 0)
                pts.emplace_back(lead->targetX, lead->targetY);
            for (const auto& wp : lead->waypoints) pts.push_back(wp);

            const bool passive =
                (lead->stance == br::UnitStance::MoveOnly);
            const SDL_Color lineCol =
                passive ? SDL_Color{70, 210, 255, 220}
                        : SDL_Color{130, 245, 130, 220};
            float prevX =
                (float(lead->x) / float(br::kSubPixel)) *
                    float(cam.zoom) - cam.x + offX;
            float prevY =
                (float(lead->y) / float(br::kSubPixel)) *
                    float(cam.zoom) - cam.y + offY;

            for (std::size_t i = 0; i < pts.size(); ++i) {
                const float wx =
                    (float(pts[i].first) + 0.5f) * scale - cam.x + offX;
                const float wy =
                    (float(pts[i].second) + 0.5f) * scale - cam.y + offY;
                SDL_SetRenderDrawColor(ren, lineCol.r, lineCol.g, lineCol.b,
                                       lineCol.a);
                SDL_RenderLine(ren, prevX, prevY, wx, wy);

                const std::string num = std::to_string(i + 1);
                const float bw =
                    float(hudFont->textWidth(num, 1)) + 6.0f;
                const float bh =
                    float(br::FontAtlas::textHeight(1)) + 4.0f;
                const SDL_FRect badge{wx - bw * 0.5f, wy - bh * 0.5f,
                                      bw, bh};
                SDL_SetRenderDrawColor(ren, 18, 22, 30, 235);
                SDL_RenderFillRect(ren, &badge);
                SDL_SetRenderDrawColor(ren, lineCol.r, lineCol.g,
                                       lineCol.b, 255);
                SDL_RenderRect(ren, &badge);
                hudFont->draw(ren, badge.x + 3.0f, badge.y + 2.0f, 1,
                              num, SDL_Color{255, 245, 160, 255});
                prevX = wx;
                prevY = wy;
            }
        }
    }

    // Снаряды: летят от стрелка к цели (визуально, см. ShotEffect).
    if (effectAtlas && effectAtlas->valid() && effects) {
        const float es = float(cam.zoom);
        for (const br::ShotEffect& e : sim.effects) {
            if (fog && fogEnabled &&
                !br::fogVisible(*fog, e.x0 / br::kCellUnits,
                                e.y0 / br::kCellUnits) &&
                !br::fogVisible(*fog, e.x1 / br::kCellUnits,
                                e.y1 / br::kCellUnits))
                continue;
            const float t =
                e.duration > 0 ? float(e.ticks) / float(e.duration) : 1.0f;
            const float wx =
                float(e.x0 + int((e.x1 - e.x0) * t)) / float(br::kSubPixel);
            const float wy =
                float(e.y0 + int((e.y1 - e.y0) * t)) / float(br::kSubPixel);
            const float ex = wx * es - cam.x + offX;
            const float ey = wy * es - cam.y + offY;
            const SDL_FRect src = effectAtlas->srcRect(*effects, e.sprite, e.frame);
            if (src.w <= 0.0f || src.h <= 0.0f) continue;

            Uint8 alpha = 255;
            float sizeScale = 1.0f;
            if (e.isImpact) {
                // Дым расширяется и плавно растворяется во второй половине.
                sizeScale = 1.0f + 0.25f * t;
                if (t > 0.5f) {
                    const float fade =
                        std::clamp(1.0f - (t - 0.5f) * 2.0f, 0.0f, 1.0f);
                    alpha = Uint8(fade * 255.0f);
                }
            }
            SDL_SetTextureAlphaMod(effectAtlas->texture(), alpha);

            const float drawW = src.w * es * sizeScale;
            const float drawH = src.h * es * sizeScale;
            const SDL_FRect dst{ex - drawW / 2.0f, ey - drawH / 2.0f,
                                drawW, drawH};
            SDL_RenderTexture(ren, effectAtlas->texture(), &src, &dst);
        }
        SDL_SetTextureAlphaMod(effectAtlas->texture(), 255);
    }

    // Пламя и дым над повреждёнными зданиями: снизу fire_weak/fire_strong,
    // сверху smoke ровно на 16 px выше, с той же фазой анимации.
    if (effectAtlas && effectAtlas->valid() && effects) {
        const int weakSprite = effects->spriteIndex("fire_weak");
        const int strongSprite = effects->spriteIndex("fire_strong");
        const int smokeSprite = effects->spriteIndex("smoke");
        const float es = float(cam.zoom);
        for (const br::BuildingState& b : sim.buildings) {
            if (!b.alive || b.buildProgress > 0) continue;
            const br::BuildingInfo* bi = rules.building(b.type);
            if (!bi || bi->key == "mine" || bi->health <= 0) continue;
            if (b.hp * 4 >= bi->health * 3) continue;
            if (fog && fogEnabled && !br::fogSeen(*fog, b.cx, b.cy)) continue;

            const bool heavy = (b.hp * 2 < bi->health);
            const int fireIdx =
                (heavy && strongSprite >= 0) ? strongSprite : weakSprite;
            if (fireIdx < 0) continue;

            const float wx = float(b.cx * br::kCellPixels + 8);
            const float wy = float(b.cy * br::kCellPixels + 4);
            const float ex = wx * es - cam.x + offX;
            const float ey = wy * es - cam.y + offY;
            const int frame = (ticks / 4 + b.id) % 3;

            const SDL_FRect fSrc =
                effectAtlas->srcRect(*effects, fireIdx, frame);
            if (fSrc.w > 0.0f && fSrc.h > 0.0f) {
                const SDL_FRect fDst{ex - fSrc.w * es / 2.0f,
                                     ey - fSrc.h * es / 2.0f,
                                     fSrc.w * es, fSrc.h * es};
                SDL_RenderTexture(ren, effectAtlas->texture(), &fSrc, &fDst);
            }

            if (smokeSprite >= 0) {
                const SDL_FRect sSrc =
                    effectAtlas->srcRect(*effects, smokeSprite, frame);
                if (sSrc.w > 0.0f && sSrc.h > 0.0f) {
                    const SDL_FRect sDst{ex - sSrc.w * es / 2.0f,
                                         ey - sSrc.h * es / 2.0f - 16.0f * es,
                                         sSrc.w * es, sSrc.h * es};
                    SDL_RenderTexture(ren, effectAtlas->texture(), &sSrc, &sDst);
                }
            }
        }
    }

    // Затемнение: невидимые клетки гасятся поверх карты и объектов.
    // Ключ --no-fog отключает слой для отладки.
    if (fog && fogEnabled) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        const float subScale = scale / float(br::kFogSubDiv);
        for (int sy = 0; sy < fog->subHeight; ++sy) {
            for (int sx = 0; sx < fog->subWidth; ++sx) {
                if (br::fogSubVisible(*fog, sx, sy)) continue;
                const SDL_FRect cell{float(sx) * subScale - cam.x + offX,
                                     float(sy) * subScale - cam.y + offY,
                                     subScale, subScale};
                if (cell.x + cell.w < 0 || cell.y + cell.h < 0 ||
                    cell.x > kWidth || cell.y > kHeight)
                    continue;
                const bool remember = br::fogSubSeen(*fog, sx, sy);
                SDL_SetRenderDrawColor(ren, 0, 0, 0, remember ? 130 : 255);
                SDL_RenderFillRect(ren, &cell);
            }
        }
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    }
}


