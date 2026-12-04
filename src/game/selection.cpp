// game/selection — выделение, группы, рамка: реализация.
//
// Подробное описание — в game/selection.h.
//
// Зависимости: game/camera.h, core/map.h, core/sim.h.
#include "game/selection.h"

#include <algorithm>

AppState gApp;

namespace {

// Чебышёвское расстояние между двумя точками (для попадания под курсор).
float chebyshev(float ax, float ay, float bx, float by) {
    const float dx = ax - bx;
    const float dy = ay - by;
    const float adx = dx < 0 ? -dx : dx;
    const float ady = dy < 0 ? -dy : dy;
    return adx > ady ? adx : ady;
}

}  // namespace

int unitUnderCursor(float x, float y, const Camera& cam, const br::MapData& map,
                    const br::SimState& sim, int owner) {
    const float wx = cam.screenToWorldX(x, map);
    const float wy = cam.screenToWorldY(y, map);

    const float limit = float(br::kCellPixels) / 2.0f + 1.0f;
    int best = -1;
    float bestDist = limit;
    for (const br::UnitState& u : sim.units) {
        if (!u.alive) continue;
        if (owner >= 0 && u.owner != owner) continue;
        const float dist = chebyshev(float(u.x) / float(br::kSubPixel),
                                     float(u.y) / float(br::kSubPixel), wx, wy);
        if (dist <= bestDist) {
            bestDist = dist;
            best = u.id;
        }
    }
    return best;
}

int corpseUnderCursor(float x, float y, const Camera& cam, const br::MapData& map,
                      const br::SimState& sim) {
    const float wx = cam.screenToWorldX(x, map);
    const float wy = cam.screenToWorldY(y, map);

    const float limit = float(br::kCellPixels) / 2.0f + 1.0f;
    int best = -1;
    float bestDist = limit;
    for (const br::UnitState& u : sim.units) {
        if (u.alive || u.corpseView < 0) continue;
        const float dist = chebyshev(float(u.x) / float(br::kSubPixel),
                                     float(u.y) / float(br::kSubPixel), wx, wy);
        if (dist <= bestDist) {
            bestDist = dist;
            best = u.id;
        }
    }
    return best;
}

int assignGroup(int index, const br::SimState& sim,
                const std::vector<int>& selection) {
    if (index < 0 || index >= 10) return 0;
    gApp.groups[std::size_t(index)].clear();
    for (int id : selection) {
        for (const br::UnitState& u : sim.units) {
            if (u.id == id && u.alive) {
                gApp.groups[std::size_t(index)].push_back(id);
                break;
            }
        }
    }
    return int(gApp.groups[std::size_t(index)].size());
}

std::vector<int> selectGroup(int index, const br::SimState& sim) {
    std::vector<int> out;
    if (index < 0 || index >= 10) return out;
    for (int id : gApp.groups[std::size_t(index)]) {
        for (const br::UnitState& u : sim.units) {
            if (u.id == id && u.alive) {
                out.push_back(id);
                break;
            }
        }
    }
    gApp.groups[std::size_t(index)] = out;
    return out;
}

int selectSameTypeOnScreen(const br::SimState& sim, const br::Content& content,
                           const Camera& cam, const br::MapData& map, int side,
                           int anchorId, float viewRight, float viewBottom,
                           std::vector<int>& selection) {
    int targetType = -1;
    for (const br::UnitState& u : sim.units) {
        if (u.id == anchorId && u.alive && u.owner == side) {
            targetType = u.type;
            break;
        }
    }
    if (targetType < 0) return 0;

    auto isWorker = [&](int type) {
        const br::UnitSprite* sp = content.catalog.byId(type);
        return sp && sp->role == "worker";
    };
    const bool anchorIsWorker = isWorker(targetType);

    selection.clear();
    selection.push_back(anchorId);

    for (const br::UnitState& u : sim.units) {
        if (selection.size() >= 12) break;
        if (!u.alive || u.inside || u.owner != side || u.id == anchorId)
            continue;
        const bool sameKind = (u.type == targetType) ||
                              (anchorIsWorker && isWorker(u.type));
        if (!sameKind) continue;

        const float sx =
            cam.worldToScreenX(float(u.x) / float(br::kSubPixel), map);
        const float sy =
            cam.worldToScreenY(float(u.y) / float(br::kSubPixel), map);
        if (sx >= 0.0f && sx <= viewRight && sy >= 0.0f && sy <= viewBottom) {
            selection.push_back(u.id);
        }
    }
    return int(selection.size());
}

int groupOfUnit(int id) {
    for (int g = 0; g < 10; ++g)
        for (int member : gApp.groups[std::size_t(g)])
            if (member == id) return g;
    return -1;
}

int groupOfSelection() {
    if (gApp.selection.empty()) return -1;
    for (int g = 0; g < 10; ++g)
        for (int member : gApp.groups[std::size_t(g)])
            if (member == gApp.selection.front()) return g;
    return -1;
}

std::vector<int> unitGroupBadges(const br::SimState& sim) {
    int maxId = -1;
    for (const br::UnitState& u : sim.units) maxId = std::max(maxId, u.id);
    std::vector<int> badges(std::size_t(maxId + 1), 0);
    for (int g = 0; g < 10; ++g) {
        for (int id : gApp.groups[std::size_t(g)]) {
            if (id >= 0 && id <= maxId) badges[std::size_t(id)] = g + 1;
        }
    }
    return badges;
}

void boxBegin(float x, float y) {
    if (gApp.pendingOrder > 0 || gApp.pendingPath || gApp.pendingWall ||
        gApp.pendingSpell >= 0 || gApp.debugPlace != 0) {
        gApp.boxActive = false;
        gApp.boxDragging = false;
        return;
    }
    gApp.boxActive = true;
    gApp.boxDragging = false;
    gApp.boxX0 = x;
    gApp.boxY0 = y;
    gApp.boxX1 = x;
    gApp.boxY1 = y;
}

void boxMove(float x, float y) {
    if (!gApp.boxActive || gApp.pendingOrder > 0 || gApp.pendingPath ||
        gApp.pendingWall || gApp.pendingSpell >= 0) {
        gApp.boxActive = false;
        gApp.boxDragging = false;
        return;
    }
    gApp.boxX1 = x;
    gApp.boxY1 = y;
    const float dx = gApp.boxX1 - gApp.boxX0;
    const float dy = gApp.boxY1 - gApp.boxY0;
    if (dx * dx + dy * dy > 25.0f) gApp.boxDragging = true;
}

int selectInBox(const br::SimState& sim, const Camera& cam, const br::MapData& map,
                int side, std::vector<int>& selection) {
    const float x0 = SDL_min(gApp.boxX0, gApp.boxX1);
    const float x1 = SDL_max(gApp.boxX0, gApp.boxX1);
    const float y0 = SDL_min(gApp.boxY0, gApp.boxY1);
    const float y1 = SDL_max(gApp.boxY0, gApp.boxY1);

    const bool shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
    if (!shift) {
        selection.clear();
    } else {
        // В группе не должно оставаться чужих юнитов.
        bool foreign = false;
        for (int id : selection)
            for (const br::UnitState& u : sim.units)
                if (u.id == id && u.owner != side) foreign = true;
        if (foreign) selection.clear();
    }

    for (const br::UnitState& u : sim.units) {
        if (!u.alive || u.inside || u.owner != side) continue;
        if (selection.size() >= 12) break;
        if (std::find(selection.begin(), selection.end(), u.id) !=
            selection.end())
            continue;
        const float sx = cam.worldToScreenX(float(u.x) / float(br::kSubPixel), map);
        const float sy = cam.worldToScreenY(float(u.y) / float(br::kSubPixel), map);
        if (sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1)
            selection.push_back(u.id);
    }
    return int(selection.size());
}
