// game/selection — выделение, группы, рамка: реализация.
//
// Подробное описание — в game/selection.h.
//
// Зависимости: game/camera.h, core/map.h, core/sim.h.
#include "game/selection.h"

#include <algorithm>

#include "core/group.h"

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

int assignGroup(AppState& app, int index, const br::SimState& sim,
                const std::vector<int>& selection) {
    if (index < 0 || index >= 10) return 0;
    app.groups[std::size_t(index)].clear();
    for (int id : selection) {
        if (int(app.groups[std::size_t(index)].size()) >= br::kMaxSquadSize)
            break;
        if (const br::UnitState* u = sim.findUnit(id); u && u->alive)
            app.groups[std::size_t(index)].push_back(id);
    }
    return int(app.groups[std::size_t(index)].size());
}

std::vector<int> selectGroup(AppState& app, int index,
                             const br::SimState& sim) {
    std::vector<int> out;
    if (index < 0 || index >= 10) return out;
    for (int id : app.groups[std::size_t(index)]) {
        if (int(out.size()) >= br::kMaxSquadSize) break;
        if (const br::UnitState* u = sim.findUnit(id); u && u->alive)
            out.push_back(id);
    }
    app.groups[std::size_t(index)] = out;
    return out;
}

int pruneDeadSelection(AppState& app, const br::SimState& sim) {
    const std::size_t before = app.selection.size();
    app.selection.erase(
        std::remove_if(app.selection.begin(), app.selection.end(),
                       [&](int id) {
                           const br::UnitState* u = sim.findUnit(id);
                           return !u || !u->alive;
                       }),
        app.selection.end());
    return int(before - app.selection.size());
}

int selectSameTypeOnScreen(const br::SimState& sim, const br::Content& content,
                           const Camera& cam, const br::MapData& map, int side,
                           int anchorId, float viewRight, float viewBottom,
                           std::vector<int>& selection) {
    const br::UnitState* anchor = sim.findUnit(anchorId);
    if (!anchor || !anchor->alive || anchor->owner != side) return 0;
    const int targetType = anchor->type;

    auto isWorker = [&](int type) {
        const br::UnitSprite* sp = content.catalog.byId(type);
        return sp && sp->role == "worker";
    };
    const bool anchorIsWorker = isWorker(targetType);

    selection.clear();
    selection.push_back(anchorId);

    for (const br::UnitState& u : sim.units) {
        if (int(selection.size()) >= br::kMaxSquadSize) break;
        if (!u.alive || u.inside || u.owner != side || u.id == anchorId)
            continue;
        const bool sameKind = (u.type == targetType) ||
                              (anchorIsWorker && isWorker(u.type));
        if (!sameKind) continue;

        const float sx =
            cam.worldToScreenX(float(u.x) / float(br::kSubPixel), map);
        const float sy =
            cam.worldToScreenY(float(u.y) / float(br::kSubPixel), map);
        const float halfCell = float(br::kCellPixels * cam.zoom) * 0.5f;
        if (sx >= 0.0f && sx <= viewRight &&
            sy >= 0.0f && (sy - halfCell) <= viewBottom) {
            selection.push_back(u.id);
        }
    }
    return int(selection.size());
}

int groupOfUnit(const AppState& app, int id) {
    for (int g = 0; g < 10; ++g)
        for (int member : app.groups[std::size_t(g)])
            if (member == id) return g;
    return -1;
}

int groupOfSelection(const AppState& app) {
    if (app.selection.empty()) return -1;
    for (int g = 0; g < 10; ++g)
        for (int member : app.groups[std::size_t(g)])
            if (member == app.selection.front()) return g;
    return -1;
}

void fillUnitGroupBadges(const AppState& app, const br::SimState& sim,
                         std::vector<int>& out) {
    // Размер — по реально существующим юнитам, а не по nextUnitId из сейва:
    // иначе большое значение счётчика заставляло бы выделять массив на
    // каждый кадр.
    std::size_t size = 0;
    for (const br::UnitState& u : sim.units)
        if (u.id >= 0) size = std::max(size, std::size_t(u.id) + 1);
    out.assign(size, 0);
    for (int g = 0; g < 10; ++g) {
        for (int id : app.groups[std::size_t(g)]) {
            if (id >= 0 && std::size_t(id) < size)
                out[std::size_t(id)] = g + 1;
        }
    }
}

std::vector<int> unitGroupBadges(const AppState& app,
                                 const br::SimState& sim) {
    std::vector<int> badges;
    fillUnitGroupBadges(app, sim, badges);
    return badges;
}

void boxBegin(AppState& app, float x, float y) {
    if (app.pendingOrder > 0 || app.pendingPath || app.pendingWall ||
        app.pendingSpell >= 0 || app.debugPlace != 0) {
        app.boxActive = false;
        app.boxDragging = false;
        return;
    }
    app.boxActive = true;
    app.boxDragging = false;
    app.boxX0 = x;
    app.boxY0 = y;
    app.boxX1 = x;
    app.boxY1 = y;
}

void boxMove(AppState& app, float x, float y) {
    if (!app.boxActive || app.pendingOrder > 0 || app.pendingPath ||
        app.pendingWall || app.pendingSpell >= 0) {
        app.boxActive = false;
        app.boxDragging = false;
        return;
    }
    app.boxX1 = x;
    app.boxY1 = y;
    const float dx = app.boxX1 - app.boxX0;
    const float dy = app.boxY1 - app.boxY0;
    if (dx * dx + dy * dy > 25.0f) app.boxDragging = true;
}

int selectInBox(const AppState& app, const br::SimState& sim,
                const Camera& cam, const br::MapData& map, int side,
                bool additive, std::vector<int>& selection) {
    const float x0 = SDL_min(app.boxX0, app.boxX1);
    const float x1 = SDL_max(app.boxX0, app.boxX1);
    const float y0 = SDL_min(app.boxY0, app.boxY1);
    const float y1 = SDL_max(app.boxY0, app.boxY1);

    if (!additive) {
        selection.clear();
    } else {
        // В группе не должно оставаться чужих юнитов.
        bool foreign = false;
        for (int id : selection) {
            if (const br::UnitState* u = sim.findUnit(id);
                u && u->owner != side) {
                foreign = true;
                break;
            }
        }
        if (foreign) selection.clear();
    }

    for (const br::UnitState& u : sim.units) {
        if (!u.alive || u.inside || u.owner != side) continue;
        if (int(selection.size()) >= br::kMaxSquadSize) break;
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
