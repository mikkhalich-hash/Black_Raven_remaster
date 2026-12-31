// render/world_view — отрисовка мира: реализация.
//
// Подробное описание — в render/world_view.h.
//
// Зависимости: render/camera.h, core и render.
#include "render/world_view.h"

#include <algorithm>
#include <cmath>

#include "core/terrain.h"
#include "core/map.h"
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

bool unitAttackRecoveryPoseVisible(const br::UnitState& u, int recoverTicks,
                                   int poseTicks) {
    if (u.attackPhase != 2 || recoverTicks <= 0 || poseTicks <= 0) return false;
    const int elapsed = recoverTicks - u.attackTicksLeft;
    return elapsed >= 0 && elapsed < poseTicks;
}

bool unitSpellEffectVisible(const br::UnitState& unit,
                            bool showUnitSpellEffects) {
    return showUnitSpellEffects &&
           (unit.auraTicks > 0 || unit.invulnTicks > 0);
}

SDL_FRect tileDstRect(float x, float y, float scale) {
    return br::snapRectToOutputGrid(x, y, scale, scale,
                                    br::OutputTransform{});
}

SDL_FRect tileDstRect(float x, float y, float scale,
                      const br::OutputTransform& tr) {
    return br::snapRectToOutputGrid(x, y, scale, scale, tr);
}

// Рисует рамку установки (отладка). Описание — в world_view.h.
void drawPlacementFrame(SDL_Renderer* ren, const Camera& cam,
                        const br::MapData& map, int cx, int cy, int size,
                        bool ok) {
    const float scale = float(cam.zoom) * float(br::kTileSide);
    const int half = size >= 2 ? 1 : 0;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    for (int dy = -half; dy <= half; ++dy)
        for (int dx = -half; dx <= half; ++dx) {
            if (size == 2 && (dx > 0 || dy > 0)) continue;
            const float wx = float((cx + dx) * br::kTileSide);
            const float wy = float((cy + dy) * br::kTileSide);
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

void drawRallyPoint(SDL_Renderer* ren, br::FontAtlas* font, const Camera& cam,
                    const br::MapData& map, int buildingCx, int buildingCy,
                    const std::vector<std::pair<int, int>>& waypoints,
                    int rallyX, int rallyY) {
    if (!ren || rallyX < 0 || rallyY < 0) return;
    const float tilePx = float(br::kTileSide);

    auto cellScreenX = [&](int cx) {
        return cam.worldToScreenX((float(cx) + 0.5f) * tilePx, map);
    };
    auto cellScreenY = [&](int cy) {
        return cam.worldToScreenY((float(cy) + 0.5f) * tilePx, map);
    };

    auto drawStepBadge = [&](float cx, float cy, int stepNum, bool isFinal) {
        const float dot = std::max(5.0f, 3.0f * float(cam.zoom));
        const SDL_FRect node{cx - dot * 0.5f, cy - dot * 0.5f, dot, dot};
        SDL_SetRenderDrawColor(ren, isFinal ? 70 : 255,
                               isFinal ? 225 : 225,
                               isFinal ? 110 : 80, 240);
        SDL_RenderFillRect(ren, &node);
        SDL_SetRenderDrawColor(ren, 20, 30, 20, 255);
        SDL_RenderRect(ren, &node);

        if (!font) return;
        const std::string label = std::to_string(stepNum);
        const int tw = font->textWidth(label, 1);
        const int th = br::FontAtlas::textHeight(1);
        const float bx = cx - float(tw) * 0.5f;
        const float by = cy + dot * 0.5f + 2.0f;
        const SDL_FRect bg{bx - 2.0f, by - 1.0f, float(tw + 4),
                           float(th + 2)};
        SDL_SetRenderDrawColor(ren, 14, 18, 24, 220);
        SDL_RenderFillRect(ren, &bg);
        SDL_SetRenderDrawColor(ren, isFinal ? 90 : 255,
                               isFinal ? 235 : 220,
                               isFinal ? 130 : 60, 255);
        SDL_RenderRect(ren, &bg);
        font->draw(ren, bx, by, 1, label,
                   isFinal ? SDL_Color{140, 255, 160, 255}
                           : SDL_Color{255, 240, 130, 255});
    };

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    float prevX = cellScreenX(buildingCx);
    float prevY = cellScreenY(buildingCy);

    for (std::size_t i = 0; i < waypoints.size(); ++i) {
        const float wx = cellScreenX(waypoints[i].first);
        const float wy = cellScreenY(waypoints[i].second);
        SDL_SetRenderDrawColor(ren, 90, 235, 130, 180);
        SDL_RenderLine(ren, prevX, prevY, wx, wy);
        drawStepBadge(wx, wy, int(i) + 1, false);
        prevX = wx;
        prevY = wy;
    }

    const float rx = cellScreenX(rallyX);
    const float ry = cellScreenY(rallyY);
    SDL_SetRenderDrawColor(ren, 90, 235, 130, 210);
    SDL_RenderLine(ren, prevX, prevY, rx, ry);
    drawStepBadge(rx, ry, int(waypoints.size()) + 1, true);

    const float poleH = std::max(10.0f, 7.0f * float(cam.zoom));
    const float flagW = std::max(7.0f, 5.0f * float(cam.zoom));
    const float flagH = std::max(5.0f, 3.5f * float(cam.zoom));
    SDL_SetRenderDrawColor(ren, 240, 240, 240, 255);
    SDL_RenderLine(ren, rx, ry, rx, ry - poleH);
    const SDL_FRect flag{rx + 1.0f, ry - poleH, flagW, flagH};
    SDL_SetRenderDrawColor(ren, 70, 225, 110, 245);
    SDL_RenderFillRect(ren, &flag);
    SDL_SetRenderDrawColor(ren, 20, 40, 25, 255);
    SDL_RenderRect(ren, &flag);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void drawTargetOutline(SDL_Renderer* ren, const Camera& cam,
                       const br::MapData& map, int cx, int cy, int size,
                       bool hostile) {
    const float scale = float(cam.zoom) * float(br::kTileSide);

    // Для 1x1 — сама клетка (cx, cy); для 2x2 и 3x3 верхний левый угол — (cx-1, cy-1).
    const int x0 = (size >= 2) ? (cx - 1) : cx;
    const int y0 = (size >= 2) ? (cy - 1) : cy;
    const float bw = float(size) * scale;
    const float bh = float(size) * scale;

    const SDL_FRect box{cam.worldToScreenX(float(x0 * br::kTileSide), map),
                        cam.worldToScreenY(float(y0 * br::kTileSide), map), bw, bh};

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
    // Значок режима — в правом нижнем углу спрайта; номер группы остаётся
    // слева и больше не сдвигает его.
    const float bx = px + scale - sz - 1.0f - offsetX;
    const float by = py + scale - sz + 1.0f;
    const SDL_FRect bg{bx, by, sz, sz};

    auto fillCircle = [&](float cx, float cy, float r) {
        const int ir = std::max(1, int(r));
        for (int dy = -ir; dy <= ir; ++dy) {
            const float span =
                std::sqrt(std::max(0.0f, r * r - float(dy) * float(dy)));
            SDL_RenderLine(ren, cx - span, cy + float(dy), cx + span,
                           cy + float(dy));
        }
    };
    auto strokeCircle = [&](float cx, float cy, float r) {
        constexpr int kSegments = 20;
        for (int i = 0; i < kSegments; ++i) {
            const float a0 = 6.2831853f * float(i) / float(kSegments);
            const float a1 = 6.2831853f * float(i + 1) / float(kSegments);
            SDL_RenderLine(ren, cx + std::cos(a0) * r,
                           cy + std::sin(a0) * r,
                           cx + std::cos(a1) * r,
                           cy + std::sin(a1) * r);
        }
    };

    SDL_SetRenderDrawColor(ren, 16, 20, 28, 235);
    if (stance == br::UnitStance::Guard) {
        fillCircle(bx + sz * 0.5f, by + sz * 0.5f, sz * 0.5f);
    } else {
        SDL_RenderFillRect(ren, &bg);
    }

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
    } else if (stance == br::UnitStance::Guard) {
        // Тот же стиль, что «Держать», но круг вместо квадрата.
        SDL_SetRenderDrawColor(ren, 255, 200, 65, 255);
        const float cx = bx + sz * 0.5f;
        const float cy = by + sz * 0.5f;
        fillCircle(cx, cy, std::max(1.5f, sz * 0.5f - 2.0f));
        strokeCircle(cx, cy, sz * 0.5f - 0.5f);
    }
}

// Значок включённой автоподдержки: сердце у священника, череп у
// некроманта. Рисуем в правом нижнем углу тем же размером, что и стойку.
void drawSupportModeBadge(SDL_Renderer* ren, float px, float py,
                          float scale, int unitType) {
    if (unitType != 5 && unitType != 14) return;
    const float sz = std::clamp(scale * 0.24f, 7.0f, 12.0f);
    const float bx = px + scale - sz - 1.0f;
    const float by = py + scale - sz + 1.0f;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 16, 20, 28, 235);
    const SDL_FRect bg{bx, by, sz, sz};
    SDL_RenderFillRect(ren, &bg);
    if (unitType == 5)
        SDL_SetRenderDrawColor(ren, 210, 45, 60, 255);
    else
        SDL_SetRenderDrawColor(ren, 215, 210, 220, 255);
    static const char* const heart[6] = {
        "0110110", "1111111", "1111111",
        "0111110", "0011100", "0001000"};
    static const char* const skull[7] = {
        "0111110", "1111111", "1101011", "1101011",
        "1111111", "0111110", "0101010"};
    const char* const* shape = unitType == 5 ? heart : skull;
    const int rows = unitType == 5 ? 6 : 7;
    const float cw = (sz - 2.0f) / 7.0f;
    const float ch = (sz - 2.0f) / float(rows);
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < 7; ++c) {
            if (shape[r][c] != '1') continue;
            const SDL_FRect q{bx + 1.0f + float(c) * cw,
                              by + 1.0f + float(r) * ch, cw + 0.35f,
                              ch + 0.35f};
            SDL_RenderFillRect(ren, &q);
        }
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void drawHoverOutline(SDL_Renderer* ren, const Camera& cam,                      const br::MapData& map, int cx, int cy, int size,
                      SDL_Color color) {
    const float scale = float(cam.zoom) * float(br::kTileSide);

    const int x0 = (size >= 2) ? (cx - 1) : cx;
    const int y0 = (size >= 2) ? (cy - 1) : cy;
    const float bw = float(size) * scale;
    const float bh = float(size) * scale;

    const SDL_FRect box{cam.worldToScreenX(float(x0 * br::kTileSide), map),
                        cam.worldToScreenY(float(y0 * br::kTileSide), map), bw, bh};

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
    const float scale = float(cam.zoom) * float(br::kTileSide);

    const int half = preview.size / 2;
    for (int dy = -half; dy <= half; ++dy)
        for (int dx = -half; dx <= half; ++dx) {
            // Блок 2x2 занимает клетки левее и выше центра.
            if (preview.size == 2 && (dx > 0 || dy > 0)) continue;
            const int cx = preview.cx + dx;
            const int cy = preview.cy + dy;
            if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) continue;
            const float px = cam.worldToScreenX(float(cx * br::kTileSide), map);
            const float py = cam.worldToScreenY(float(cy * br::kTileSide), map);
            SDL_FRect cell{px, py, scale, scale};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            if (preview.ok)
                SDL_SetRenderDrawColor(ren, 80, 200, 90, 90);
            else
                SDL_SetRenderDrawColor(ren, 210, 70, 70, 90);
            SDL_RenderFillRect(ren, &cell);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

    const float bx = cam.worldToScreenX(float((preview.cx - 1) * br::kTileSide), map);
    const float by = cam.worldToScreenY(float((preview.cy - 1) * br::kTileSide), map);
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

float unitManaFraction(int mana, const br::UnitStats* stats, int maxMana) {
    if (!stats || stats->mana <= 0 || maxMana <= 0) return 0.0f;
    return std::clamp(float(mana) / float(maxMana), 0.0f, 1.0f);
}

SDL_FRect unitSpriteRect(float px, float py, float scale, bool big,
                         int offsetPercent) {
    const float uh = scale * float(br::UnitAtlas::kCell) /
                     float(br::kTileSide);
    const float baseY = big ? py + (scale - uh) / 2.0f
                            : py + scale - uh;
    return SDL_FRect{px - (uh - scale) / 2.0f,
                     baseY + scale * float(offsetPercent) / 100.0f, uh, uh};
}

void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const br::SimState& sim, const std::vector<int>& selection,
               const Camera& cam,
               std::uint64_t animationMs, int ticks, const br::Rules& rules,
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
               bool showUnitHealth,
               int hoveredUnitId, int hoveredBuildingId, int maxMana,
               int unitSpriteOffsetYPercent, bool showUnitSpellEffects) {
    SDL_SetRenderDrawColor(ren, 12, 12, 18, 255);
    SDL_RenderClear(ren);

    const int tilePx = br::kTileSide;
    const float scale = float(cam.zoom) * float(tilePx);
    const br::OutputTransform outTr = br::queryOutputTransform(ren);

    // Размер видимой области берём из камеры; 0 — карта целиком.
    const float viewW = cam.viewW > 0.0f ? cam.viewW : 1280.0f;
    const float viewH = cam.viewH > 0.0f ? cam.viewH : 720.0f;

    // cam.viewH обрезан по верхнему краю нижней панели HUD: под ней лежит
    // часть карты, которую тоже надо дорисовать. Панель полупрозрачная,
    // поэтому фон и туман войны продлеваем до фактического низа вывода —
    // иначе сквозь неё просвечивали неразведанные тайлы.
    int outW = 0;
    int outH = 0;
    if (ren) SDL_GetCurrentRenderOutputSize(ren, &outW, &outH);
    const float fogViewH = std::max(viewH, float(outH));

    // Если карта меньше окна — центрируем её; иначе прижимаем к левому краю.
    const float offX = cam.worldToScreenX(0.0f, map) + cam.x;
    const float offY = cam.worldToScreenY(0.0f, map) + cam.y;

    // Слой 1: фон. Клетки, занятые зданиями, пропускаем — их рисует слой
    // объектов. Маска и блоки приходят готовыми из content (собраны один
    // раз при загрузке), поэтому на каждый кадр карту не сканируем.

    for (std::uint16_t cy = 0; cy < map.height; ++cy) {
        const float dy = float(cy) * scale - cam.y + offY;
        if (dy > fogViewH || dy + scale < 0) continue;
        for (std::uint16_t cx = 0; cx < map.width; ++cx) {
            const bool underBuilding =
                buildingMask[std::size_t(cy) * map.width + cx] != 0;
            // В PNG-листе у зданий прозрачный фон: под ними нужна земля,
            // иначе сквозь окна будет чёрная дыра.
            const float dx = float(cx) * scale - cam.x + offX;
            if (dx > viewW || dx + scale < 0) continue;
            const SDL_FRect dst = tileDstRect(dx, dy, scale, outTr);
            // Кадр анимированного тайла выбирает общая таблица Content.
            const int t = underBuilding ? 1 : atlas.animatedTile(
                br::resolveTile(map, cx, cy), animationMs);
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }

    // Слой 2: здания (отсортированные по нижней границе на земле),
    // затем юниты (отсортированные по Y).
    const br::View view{cam.x, cam.y, cam.zoom, offX, offY};
    // Буфер индексов переиспользуется между кадрами: сортировка нужна
    // каждый кадр, а аллокация на кадр в отрисовке нежелательна.
    static thread_local std::vector<std::size_t> sortedBlocks;
    sortedBlocks.resize(blocks.size());
    for (std::size_t i = 0; i < blocks.size(); ++i) sortedBlocks[i] = i;
    std::stable_sort(sortedBlocks.begin(), sortedBlocks.end(),
                     [&](std::size_t ia, std::size_t ib) {
                         const br::BuildingBlock& a = blocks[ia];
                         const br::BuildingBlock& b = blocks[ib];
                         const int botA = a.cy + (a.size == 3 ? 2 : 1);
                         const int botB = b.cy + (b.size == 3 ? 2 : 1);
                         return botA < botB;
                     });
    for (std::size_t idx : sortedBlocks) {
        const br::BuildingBlock& b = blocks[idx];
        const float bx0 = float(b.cx - 1) * scale - cam.x + offX;
        const float by0 = float(b.cy - 1) * scale - cam.y + offY;
        const float bw = float(b.size == 2 ? 2 : 3) * scale;
        const float bh = bw;
        if (bx0 + bw < 0.0f || by0 + bh < 0.0f || bx0 > viewW ||
            by0 > viewH)
            continue;
        br::drawBuilding(ren, map, atlas, buildingFrames, b, view, 0);
    }

    // Выделенное здание: золотистая рамка вокруг блока и полоска прочности.
    if (selectedBuilding >= 0) {
        if (const br::BuildingState* bPtr = sim.findBuilding(selectedBuilding);
            bPtr && bPtr->alive &&
            (!fog || !fogEnabled || br::fogSeen(*fog, bPtr->cx, bPtr->cy))) {
            const br::BuildingState& b = *bPtr;

            const float bx = float(b.cx - 1) * scale - cam.x + offX;
            const float by = float(b.cy - 1) * scale - cam.y + offY;
            const float bw = (b.size == 2 ? 2.0f : 3.0f) * scale;
            const float bh = bw;

            if (bx + bw >= 0 && by + bh >= 0 && bx <= viewW && by <= viewH) {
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
        }
    }

    // Наведение на здание: пунктирные уголки, если оно не выделено.
    if (hoveredBuildingId >= 0 && hoveredBuildingId != selectedBuilding) {
        if (const br::BuildingState* bPtr = sim.findBuilding(hoveredBuildingId);
            bPtr && bPtr->alive &&
            (!fog || !fogEnabled || br::fogSeen(*fog, bPtr->cx, bPtr->cy))) {
            const br::BuildingState& b = *bPtr;
            const float bx = float(b.cx - 1) * scale - cam.x + offX;
            const float by = float(b.cy - 1) * scale - cam.y + offY;
            const float bw = (b.size == 2 ? 2.0f : 3.0f) * scale;
            const float bh = bw;
            if (bx + bw >= 0 && by + bh >= 0 && bx <= viewW && by <= viewH)
                drawDashedCornerSelection(
                    ren, bx - 1.0f, by - 1.0f, bw + 2.0f, bh + 2.0f,
                    std::max(8.0f, bw * 0.22f), 2.0f,
                    SDL_Color{235, 235, 235, 210});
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
              [&](const Item& a, const Item& b) {
                  // Трупы — строго перед живыми: иначе труп, лежащий на
                  // 1 субпиксель ниже бойца на той же клетке, рисуется
                  // поверх него. При совпадении alive и bottom — по
                  // индексу, чтобы не мерцало от кадра к кадру.
                  const bool aliveA = sim.units[a.index].alive;
                  const bool aliveB = sim.units[b.index].alive;
                  if (aliveA != aliveB) return !aliveA;
                  if (a.bottom != b.bottom) return a.bottom < b.bottom;
                  return a.index < b.index;
              });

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
        if (px + scale < 0 || py + scale < 0 || px > viewW || py > viewH) continue;
        const br::UnitSprite* desc = catalog.byId(u.type);

        // Палитра стороны: бумага (фон клетки) и чернила (тело).
        const br::SidePalette& pal = catalog.paletteOf(u.owner);
        // Ячейка атласа 24×24 при клетке 16: крупные юниты выходят за
        // клетку, обычные стоят на её нижней границе. Катапульту
        // центрируем по клетке; пользовательский сдвиг общий для всех.
        const SDL_FRect dst = unitSpriteRect(
            px, py, scale, desc && desc->big, unitSpriteOffsetYPercent);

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
            // Пустой прямоугольник — вида нет (например, крупный труп без
            // своей текстуры): рисовать из области вне атласа нельзя.
            if (csrc.w <= 0.0f || csrc.h <= 0.0f) continue;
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
    // Кадр удара показываем на замахе. Катапульты после вылета снаряда
    // остаются в позе выстрела ещё attack_ticks (10) тиков восстановления:
    // иначе поза исчезает ровно в момент появления камня и выстрел визуально
    // «переставлен» с кадром. Остальные типы поведение не меняют.
    bool attacking = (u.attackPhase == 1);
    if (!attacking && u.attackPhase == 2 && desc && desc->attackTicks > 0) {
        if (const br::UnitStats* poseStats = rules.unit(u.type);
            poseStats && poseStats->attackType == "siege")
            attacking = unitAttackRecoveryPoseVisible(
                u, br::unitAttackRecoverTicks(*poseStats), desc->attackTicks);
    }
        // Стоящий юнит не переступает: в оригинале поза стоя статична,
        // шаг анимации меняется только в движении.
        // Анимация шагов идёт и в бою, и при рубке: иначе между ударами
        // спрайт замирает на одном кадре.
        int step = 0;
        if (desc && desc->steps > 0) {
            // Кадры шага только при реальном движении: юнит с пустым
            // маршрутом или застрявший в заторе не должен «идти на месте».
            if (u.action == br::UnitAction::Move && u.movedThisTick) {
                // Кадры шага по таймеру симуляции: при 3-4 px/тик
                // привязка к координате заставляла ноги залипать.
                const int period =
                    desc->stepTicks > 0 ? desc->stepTicks : 4;
                step = (sim.tick / period) % desc->steps;
            } else if (u.action == br::UnitAction::Harvest &&
                       desc->stepTicks > 0) {
                // У атаки шаговые кадры не крутятся: иначе стоящий в
                // Guard/Attack юнит «топчется». Замах/удар показывается
                // через attackPhase == 1 и unitFrameIndex(attacking).
                step = (ticks / desc->stepTicks) % desc->steps;
            }
        }
        const int spriteDir = br::unitSpriteDirection(u.direction);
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
            if (showUnitHealth && (wounded || picked)) {
                const float ratio = st->health > 0
                                        ? float(u.hp) / float(st->health)
                                        : 0.0f;
                const float barW = scale * 0.9f;
                const float barX = px + scale * 0.05f;
            // У крупного спрайта полоска здоровья идёт над его верхом,
            // а не над клеткой: после центрирования иначе легла бы на тело.
            const float barY = ((desc && desc->big) ? dst.y : py) - 5.0f;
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
                    const float mR = unitManaFraction(u.mana, st, maxMana);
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
            float supportShift = 0.0f;
            if (u.autoSupport && (u.type == 5 || u.type == 14)) {
                drawSupportModeBadge(ren, px, py, scale, u.type);
                supportShift =
                    std::clamp(scale * 0.24f, 7.0f, 12.0f) + 2.0f;
            }
            drawUnitStanceBadge(ren, px, py, scale, u.stance,
                                stanceOffsetX + supportShift);
        }

        if (gDebugCells) {
            // Рамка самой клетки: по ней видно, совпадает ли спрайт с клеткой.
            const SDL_FRect cellRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 0, 0, 255);
            SDL_RenderRect(ren, &cellRect);
        }
    }
    for (int side = 0; side < 4; ++side)
        if (SDL_Texture* t = units.texture(side))
            SDL_SetTextureColorMod(t, 255, 255, 255);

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
            for (const auto& wp : lead->waypoints)
                pts.emplace_back(wp.x, wp.y);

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

    // Долгоживущие эффекты заклинаний: пояс/сфера привязаны к юниту,
    // смерч — к своему полю. Они уже хранятся в SimState (тикают и
    // сохраняются), поэтому отдельных сущностей и полей сейва не нужно.
    if (effectAtlas && effectAtlas->valid() && effects) {
        const float es = float(cam.zoom);
        auto drawWorldSprite = [&](int sprite, int frame, float wx, float wy) {
            if (sprite < 0) return;
            const SDL_FRect src = effectAtlas->srcRect(*effects, sprite, frame);
            if (src.w <= 0.0f || src.h <= 0.0f) return;
            const float ex = wx * es - cam.x + offX;
            const float ey = wy * es - cam.y + offY;
            const SDL_FRect dst{ex - src.w * es / 2.0f,
                                ey - src.h * es / 2.0f, src.w * es,
                                src.h * es};
            if (dst.x + dst.w < 0.0f || dst.y + dst.h < 0.0f ||
                dst.x > viewW || dst.y > viewH)
                return;
            SDL_RenderTexture(ren, effectAtlas->texture(), &src, &dst);
        };
        const int auraSprite = effects->spriteIndex("shield_magic");
        const int sphereSprite = effects->spriteIndex("priest_magic");
        for (const br::UnitState& u : sim.units) {
            if (!u.alive || u.inside) continue;
            if (fog && fogEnabled &&
                !br::fogVisible(*fog, u.x / br::kCellUnits,
                                u.y / br::kCellUnits))
                continue;
            const float wx = float(u.x) / float(br::kSubPixel);
            const float wy = float(u.y) / float(br::kSubPixel);
            if (unitSpellEffectVisible(u, showUnitSpellEffects)) {
                if (u.auraTicks > 0)
                    drawWorldSprite(auraSprite, (ticks / 3) % 3, wx, wy);
                if (u.invulnTicks > 0)
                    drawWorldSprite(sphereSprite, 0, wx, wy);
            }
        }
        const int tornadoSprite = effects->spriteIndex("kung_magic");
        for (const br::SpellField& f : sim.spellFields) {
            if (f.spell != 14 || f.ticks <= 0) continue;
            if (fog && fogEnabled &&
                !br::fogVisible(*fog, f.x, f.y))
                continue;
            const float wx =
                f.px >= 0
                    ? float(f.px) / float(br::kSubPixel)
                    : float(f.x * br::kCellPixels + 8);
            const float wy =
                f.py >= 0
                    ? float(f.py) / float(br::kSubPixel)
                    : float(f.y * br::kCellPixels + 8);
            drawWorldSprite(tornadoSprite, (ticks / 3) % 3,
                            wx, wy);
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
            if (dst.x + dst.w < 0.0f || dst.y + dst.h < 0.0f ||
                dst.x > viewW || dst.y > viewH) continue;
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
            const float margin = 24.0f * es;
            if (ex + margin < 0.0f || ey + margin < 0.0f ||
                ex - margin > viewW || ey - margin - 16.0f * es > viewH)
                continue;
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
    // Ограничиваем цикл видимой областью и объединяем соседние подклетки
    // одного состояния в горизонтальные полосы.
    if (fog && fogEnabled && fog->subWidth > 0 && fog->subHeight > 0) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        const float subScale = scale / float(br::kFogSubDiv);
        const int sx0 =
            std::max(0, int(std::floor((cam.x - offX) / subScale)));
        const int sy0 =
            std::max(0, int(std::floor((cam.y - offY) / subScale)));
        const int sx1 = std::min(
            fog->subWidth,
            int(std::ceil((float(viewW) + cam.x - offX) / subScale)));
        const int sy1 = std::min(
            fog->subHeight,
            int(std::ceil((fogViewH + cam.y - offY) / subScale)));

        for (int sy = sy0; sy < sy1; ++sy) {
            const float cellY = float(sy) * subScale - cam.y + offY;
            int sx = sx0;
            while (sx < sx1) {
                if (br::fogSubVisible(*fog, sx, sy)) {
                    ++sx;
                    continue;
                }
                const bool remember = br::fogSubSeen(*fog, sx, sy);
                int runEnd = sx + 1;
                while (runEnd < sx1 &&
                       !br::fogSubVisible(*fog, runEnd, sy) &&
                       br::fogSubSeen(*fog, runEnd, sy) == remember) {
                    ++runEnd;
                }
                const SDL_FRect runRect{
                    float(sx) * subScale - cam.x + offX, cellY,
                    float(runEnd - sx) * subScale, subScale};
                SDL_SetRenderDrawColor(ren, 0, 0, 0, remember ? 130 : 255);
                SDL_RenderFillRect(ren, &runRect);
                sx = runEnd;
            }
        }
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    }
}
