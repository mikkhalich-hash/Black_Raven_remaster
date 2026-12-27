// editor/view — отрисовка кадра редактора без изменения документа.
#include "editor/view.h"

#include <algorithm>
#include <string>

#include "core/terrain.h"
#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/help_overlay.h"
#include "editor/layout.h"
#include "editor/operations.h"
#include "editor/ui_shell.h"
#include "render/atlas.h"
#include "render/font.h"
#include "render/scene.h"
#include "render/units.h"

namespace ed {

namespace {

constexpr int kWidth = kCanvasWidth;
constexpr int kHeight = kCanvasHeight;
constexpr int kPanel = kPanelWidth;
constexpr int kPalCols = kPaletteCols;
constexpr int kPalRows = kPaletteRows;
constexpr int kPalCell = kPaletteCell;

void paletteRect(SDL_FRect& out) { out = ed::paletteRect(); }
void propertyRects(SDL_FRect out[4]) { ed::propertyRects(out); }
int buildingCount() { return int(gBuildings.size()); }

double getNumber(const br::json::Value& obj, const char* key, double fallback) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asNumber(fallback) : fallback;
}

std::string getString(const br::json::Value& obj, const char* key) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

const char* triggerWhenName(br::TriggerWhen when) {
    switch (when) {
        case br::TriggerWhen::Time: return "время";
        case br::TriggerWhen::ZoneEntered: return "вход в зону";
        case br::TriggerWhen::UnitsInZone: return "юниты в зоне";
        default: return "нет";
    }
}

const char* triggerThenName(br::TriggerThen then) {
    switch (then) {
        case br::TriggerThen::Win: return "победа";
        case br::TriggerThen::Lose: return "поражение";
        case br::TriggerThen::Message: return "сообщение";
        default: return "нет";
    }
}

void drawZoneFrame(SDL_Renderer* ren, const SDL_FRect& r, SDL_Color color,
                   float thickness, Uint8 fillAlpha) {
    if (r.w <= 0.0f || r.h <= 0.0f) return;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, fillAlpha);
    SDL_RenderFillRect(ren, &r);
    const float t = std::min(thickness, std::min(r.w, r.h) / 2.0f);
    SDL_SetRenderDrawColor(ren, color.r, color.g, color.b, color.a);
    const SDL_FRect top{r.x, r.y, r.w, t};
    const SDL_FRect bottom{r.x, r.y + r.h - t, r.w, t};
    const SDL_FRect left{r.x, r.y, t, r.h};
    const SDL_FRect right{r.x + r.w - t, r.y, t, r.h};
    SDL_RenderFillRect(ren, &top);
    SDL_RenderFillRect(ren, &bottom);
    SDL_RenderFillRect(ren, &left);
    SDL_RenderFillRect(ren, &right);
}

void drawZoneLabel(SDL_Renderer* ren, br::FontAtlas& font, const SDL_FRect& r,
                   const br::Zone& zone, bool selected, SDL_Color accent) {
    if (!font.valid()) return;
    const std::string label = "Зона " + std::to_string(zone.id);
    const int tw = font.textWidth(label, 1);
    const SDL_FRect tag{r.x + 3.0f, r.y + 3.0f, float(tw + 6), 12.0f};
    if (selected) {
        SDL_SetRenderDrawColor(ren, 255, 225, 60, 255);
        SDL_RenderFillRect(ren, &tag);
        font.draw(ren, tag.x + 3.0f, tag.y + 2.0f, 1, label,
                  SDL_Color{25, 28, 38, 255});
    } else {
        SDL_SetRenderDrawColor(ren, 12, 16, 26, 220);
        SDL_RenderFillRect(ren, &tag);
        font.draw(ren, tag.x + 3.0f, tag.y + 2.0f, 1, label, accent);
    }
    if (zone.name.empty() || zone.name == label) return;
    const std::string name =
        font.fitText(zone.name, std::max(24.0f, r.w - 8.0f), 1, 1);
    if (name.empty()) return;
    const int nw = font.textWidth(name, 1);
    const SDL_FRect nameTag{r.x + 3.0f, r.y + 16.0f, float(nw + 6), 12.0f};
    if (nameTag.y + nameTag.h > r.y + r.h) return;
    SDL_SetRenderDrawColor(ren, 12, 16, 26, 200);
    SDL_RenderFillRect(ren, &nameTag);
    font.draw(ren, nameTag.x + 3.0f, nameTag.y + 2.0f, 1, name,
              selected ? SDL_Color{255, 240, 150, 255}
                       : SDL_Color{210, 230, 240, 255});
}

std::string triggerWhenText(const br::Trigger& t) {
    if (t.when == br::TriggerWhen::None && !t.whenRaw.empty())
        return t.whenRaw;
    return triggerWhenName(t.when);
}

std::string triggerThenText(const br::Trigger& t) {
    if (t.then == br::TriggerThen::None && !t.thenRaw.empty())
        return t.thenRaw;
    return triggerThenName(t.then);
}

void drawScenarioBadge(SDL_Renderer* ren, const SDL_FRect& r,
                       const std::string& text, bool selected,
                       SDL_Color accent) {
    if (!gFont.valid() || r.w <= 0.0f || r.h <= 0.0f) return;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 12, 16, 26, 225);
    SDL_RenderFillRect(ren, &r);
    SDL_SetRenderDrawColor(ren, accent.r, accent.g, accent.b, accent.a);
    SDL_RenderRect(ren, &r);
    if (selected) {
        const SDL_FRect bar{r.x, r.y, 3.0f, r.h};
        SDL_SetRenderDrawColor(ren, accent.r, accent.g, accent.b, 255);
        SDL_RenderFillRect(ren, &bar);
    }
    gFont.draw(ren, r.x + (selected ? 6.0f : 4.0f), r.y + 2.0f, 1, text,
               selected ? SDL_Color{255, 246, 190, 255} : accent);
}

// Визуальные связи сценария: зона -> бейдж триггера. Бейджи-время
// (без зоны) перечислены в панели «Сценарий миссии».
void drawScenarioConnections(SDL_Renderer* ren, const br::Mission& mission,
                             const Camera& cam, float scale, float offX,
                             float offY, float viewW, float viewH) {
    if (!gEdit.scenarioOpen || !gEdit.showZones) return;
    std::vector<int> slots(mission.zones.size(), 0);
    for (int i = 0; i < int(mission.triggers.size()); ++i) {
        const br::Trigger& t = mission.triggers[std::size_t(i)];
        if (t.zone < 0) continue;
        int zi = -1;
        for (int j = 0; j < int(mission.zones.size()); ++j)
            if (mission.zones[std::size_t(j)].id == t.zone) {
                zi = j;
                break;
            }
        if (zi < 0) continue;
        const br::Zone& z = mission.zones[std::size_t(zi)];
        const SDL_FRect zr{float(z.x) * scale - cam.x + offX,
                           float(z.y) * scale - cam.y + offY,
                           float(z.w) * scale, float(z.h) * scale};
        std::string text = "Т" + std::to_string(t.id) + ": " +
                           triggerWhenText(t) + " -> " +
                           triggerThenText(t);
        text = gFont.fitText(text, 220.0f, 1, 1);
        const float bw = float(gFont.textWidth(text, 1)) + 11.0f;
        const float bh = 14.0f;
        const float slotOffset =
            float(slots[std::size_t(zi)]) * (bh + 3.0f);
        ++slots[std::size_t(zi)];
        // Предпочитаем подпись справа от зоны; если она не помещается —
        // над зоной, затем под ней, и только потом слева. Это не даёт
        // подписи уходить под панель сценария у левого края.
        float bx = zr.x + zr.w + 8.0f;
        float by = zr.y + 4.0f + slotOffset;
        if (bx + bw > viewW - 4.0f) {
            const float centered = std::clamp(
                zr.x + (zr.w - bw) * 0.5f, 4.0f,
                std::max(4.0f, viewW - bw - 4.0f));
            if (zr.y - bh - 4.0f - slotOffset >= 4.0f) {
                bx = centered;
                by = zr.y - bh - 4.0f - slotOffset;
            } else if (zr.y + zr.h + 4.0f + slotOffset + bh <=
                       viewH - 4.0f) {
                bx = centered;
                by = zr.y + zr.h + 4.0f + slotOffset;
            } else {
                bx = std::max(4.0f, zr.x - bw - 8.0f);
                by = std::clamp(zr.y + 4.0f + slotOffset, 4.0f,
                                std::max(4.0f, viewH - bh - 4.0f));
            }
        } else {
            by = std::clamp(by, 4.0f,
                            std::max(4.0f, viewH - bh - 4.0f));
        }
        const bool selected = i == gEdit.selectedTrigger;
        const SDL_Color accent =
            selected ? SDL_Color{255, 225, 60, 255}
                     : SDL_Color{225, 145, 255, 235};
        const float midY = by + bh * 0.5f;
        const float zy = std::clamp(midY, zr.y, zr.y + zr.h);
        const float zx = bx > zr.x + zr.w ? zr.x + zr.w : zr.x;
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, accent.r, accent.g, accent.b,
                               selected ? 235 : 175);
        SDL_RenderLine(ren, zx, zy, bx, midY);
        if (selected) SDL_RenderLine(ren, zx, zy + 1.0f, bx, midY + 1.0f);
        drawScenarioBadge(ren, SDL_FRect{bx, by, bw, bh}, text, selected,
                          accent);
    }
}

// Рисует кадр редактора.
//
// Логика:
//   1. Тайлы карты (с развёрткой каймы и анимацией воды).
//   2. Сетка при зуме ≥ 2, подсветка клетки под курсором, юниты.
//   3. Панель: выбранный тайл, палитра, подсказка, состояние.
//
// Вход: ren, atlas, units, catalog, map, cam, animationMs, ticks, files.
void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas,
               const br::BuildingFrames& frames, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const Camera& cam, std::uint64_t animationMs, int ticks,
               const ed::FileOps& files) {
    SDL_SetRenderDrawColor(ren, 12, 12, 18, 255);
    SDL_RenderClear(ren);

    SDL_Rect mapViewport{0, 0, kWidth, kHeight};
    if (gEdit.imguiShell)
        mapViewport = SDL_Rect{int(gEdit.viewX), int(gEdit.viewY),
                               int(gEdit.viewW), int(gEdit.viewH)};
    SDL_SetRenderViewport(ren, &mapViewport);
    SDL_SetRenderClipRect(ren, nullptr);

    const int area = gEdit.imguiShell ? int(gEdit.viewW) : (kWidth - kPanel);
    const int viewH = gEdit.imguiShell ? int(gEdit.viewH) : kHeight;
    const float scale = float(cam.zoom) * float(br::kTileSide);
    const float offX = cam.worldToScreenX(0.0f, map) + cam.x;
    const float offY = cam.worldToScreenY(0.0f, map) + cam.y;

    // Видимая область в клетках.
    const int cx0 = int((cam.x) / scale);
    const int cy0 = int((cam.y) / scale);
    const int cx1 = SDL_min(int((cam.x + area) / scale) + 1, int(map.width));
    const int cy1 = SDL_min(int((cam.y + viewH) / scale) + 1, int(map.height));

    // Слой 1: фон. Клетки зданий пропускаем — их рисует слой объектов.
    std::vector<char> buildingMask;
    std::vector<br::BuildingBlock> blocks;
    if (gEdit.showBuildings)
        blocks = br::collectBuildings(map, &buildingMask);

    for (int cy = SDL_max(0, cy0); cy < cy1; ++cy) {
        for (int cx = SDL_max(0, cx0); cx < cx1; ++cx) {
            const bool underBuilding =
                !buildingMask.empty() &&
                buildingMask[std::size_t(cy) * map.width + cx] != 0;
            const SDL_FRect dst{float(cx) * scale - cam.x + offX,
                                float(cy) * scale - cam.y + offY, scale, scale};
            const int t = underBuilding ? 1 : atlas.animatedTile(
                br::resolveTile(map, cx, cy), animationMs);
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }

    if (cam.zoom >= 2) {
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 50);
        for (int cx = SDL_max(0, cx0); cx <= cx1; ++cx) {
            const float px = float(cx) * scale - cam.x + offX;
            SDL_RenderLine(ren, px, 0.0f, px, float(viewH));
        }
        for (int cy = SDL_max(0, cy0); cy <= cy1; ++cy) {
            const float py = float(cy) * scale - cam.y + offY;
            SDL_RenderLine(ren, 0.0f, py, float(area), py);
        }
    }

    if (gEdit.resizeOpen) {
        const SDL_FRect r{offX - cam.x,
                          offY - cam.y,
                          float(gEdit.resizeW) * scale,
                          float(gEdit.resizeH) * scale};
        SDL_SetRenderDrawColor(ren, 255, 230, 100, 255);
        SDL_RenderRect(ren, &r);
    }

    // Зоны миссии и протягиваемый прямоугольник (режимы 3/4); при открытой
    // панели сценария зоны и связи показываются в любом режиме.
    if ((gEdit.mode >= 3 || gEdit.scenarioOpen) && gEdit.showZones) {
        const br::Mission& mission = gEdit.doc.mission;
        int referencedZone = -1;
        if ((gEdit.mode == ModeTriggers || gEdit.scenarioOpen) &&
            gEdit.selectedTrigger >= 0 &&
            gEdit.selectedTrigger < int(mission.triggers.size()))
            referencedZone = mission.triggers[std::size_t(
                gEdit.selectedTrigger)].zone;
        for (std::size_t i = 0; i < mission.zones.size(); ++i) {
            const br::Zone& z = mission.zones[i];
            const SDL_FRect r{float(z.x) * scale - cam.x + offX,
                              float(z.y) * scale - cam.y + offY,
                              float(z.w) * scale, float(z.h) * scale};
            const bool selected = int(i) == gEdit.selectedZone;
            const bool referenced = z.id == referencedZone;
            const SDL_Color accent =
                selected ? SDL_Color{255, 225, 60, 255}
                : referenced ? SDL_Color{225, 145, 255, 255}
                             : SDL_Color{80, 220, 255, 235};
            const Uint8 fill = selected ? 58 : (referenced ? 42 : 24);
            drawZoneFrame(ren, r, accent, selected ? 4.0f
                                               : (referenced ? 3.0f : 2.0f),
                         fill);
            drawZoneLabel(ren, gFont, r, z, selected, accent);
        }
        if (gEdit.zoneDrag && gCursorX >= 0 && gCursorY >= 0) {
            const int x0 = std::min(gEdit.zoneDragX, gCursorX);
            const int y0 = std::min(gEdit.zoneDragY, gCursorY);
            const int x1 = std::max(gEdit.zoneDragX, gCursorX);
            const int y1 = std::max(gEdit.zoneDragY, gCursorY);
            const SDL_FRect r{float(x0) * scale - cam.x + offX,
                              float(y0) * scale - cam.y + offY,
                              float(x1 - x0 + 1) * scale,
                              float(y1 - y0 + 1) * scale};
            drawZoneFrame(ren, r, SDL_Color{255, 255, 255, 255}, 3.0f, 36);
        }
    }
    if (gEdit.scenarioOpen)
        drawScenarioConnections(ren, gEdit.doc.mission, cam, scale, offX,
                                offY, float(area), float(viewH));

    if (gEdit.hasSelection ||
        (gEdit.selecting && gCursorX >= 0 && gCursorY >= 0)) {
        const int sx0 = gEdit.selecting
                            ? std::min(gEdit.selectStartX, gCursorX)
                            : gEdit.selX0;
        const int sy0 = gEdit.selecting
                            ? std::min(gEdit.selectStartY, gCursorY)
                            : gEdit.selY0;
        const int sx1 = gEdit.selecting
                            ? std::max(gEdit.selectStartX, gCursorX)
                            : gEdit.selX1;
        const int sy1 = gEdit.selecting
                            ? std::max(gEdit.selectStartY, gCursorY)
                            : gEdit.selY1;
        const SDL_FRect r{float(sx0) * scale - cam.x + offX,
                          float(sy0) * scale - cam.y + offY,
                          float(sx1 - sx0 + 1) * scale,
                          float(sy1 - sy0 + 1) * scale};
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 235);
        SDL_RenderRect(ren, &r);
    }

    if (gCursorX >= 0 && gCursorY >= 0) {
        if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
            gEdit.buildType < buildingCount()) {
            const BuildingBrush& bb =
                gBuildings[std::size_t(gEdit.buildType)];
            const int bsize = bb.size;
            const float x0 = float(gCursorX - 1) * scale - cam.x + offX;
            const float y0 = float(gCursorY - 1) * scale - cam.y + offY;
            const SDL_FRect r{x0, y0, float(bsize) * scale,
                              float(bsize) * scale};
            SDL_SetRenderDrawColor(ren, 120, 255, 160, 230);
            SDL_RenderRect(ren, &r);
            const SDL_FRect center{float(gCursorX) * scale - cam.x + offX,
                                   float(gCursorY) * scale - cam.y + offY,
                                   scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 255, 0, 220);
            SDL_RenderRect(ren, &center);
        } else {
            const SDL_FRect r{float(gCursorX) * scale - cam.x + offX,
                              float(gCursorY) * scale - cam.y + offY,
                              scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 255, 0, 220);
            SDL_RenderRect(ren, &r);
        }
    }

    // Слой 2: здания и юниты вместе, снизу вверх по нижней границе.
    struct Item { float bottom; int kind; std::size_t index; };
    static thread_local std::vector<Item> items;
    items.clear();
    items.reserve(blocks.size() + map.units.size());
    if (gEdit.showBuildings)
        for (std::size_t i = 0; i < blocks.size(); ++i)
            items.push_back({float(blocks[i].cy + 1) * scale, 0, i});
    if (gEdit.showUnits)
        for (std::size_t i = 0; i < map.units.size(); ++i)
            items.push_back({float(map.units[i].y + 1) * scale, 1, i});
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.bottom != b.bottom) return a.bottom < b.bottom;
        return a.kind < b.kind;
    });

    const br::View view{cam.x, cam.y, cam.zoom, offX, offY};
    for (const Item& it : items) {
        if (it.kind == 0) {
            br::drawBuilding(ren, map, atlas, frames, blocks[it.index], view,
                             0);
            continue;
        }
        const auto& u = map.units[it.index];
        const float uh = scale * float(br::UnitAtlas::kCell) /
                         float(br::kTileSide);
        const float px = float(u.x) * scale - cam.x + offX;
        const float py = float(u.y) * scale - cam.y + offY;
        const br::SidePalette& pal = catalog.paletteOf(u.owner);
        const bool ext = units.isExternal(u.type);
        if (!ext) {
            const SDL_FRect paperRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, Uint8((pal.paper >> 16) & 0xFF),
                                   Uint8((pal.paper >> 8) & 0xFF),
                                   Uint8(pal.paper & 0xFF), 255);
            SDL_RenderFillRect(ren, &paperRect);
        }
        // Внешний спрайт рисуем как есть, встроенный — в цвете чернил.
        SDL_Texture* unitTex = units.texture(u.owner);
        if (ext) SDL_SetTextureColorMod(unitTex, 255, 255, 255);
        else SDL_SetTextureColorMod(unitTex, Uint8((pal.ink >> 16) & 0xFF),
                                    Uint8((pal.ink >> 8) & 0xFF),
                                    Uint8(pal.ink & 0xFF));

        const br::UnitSprite* desc = catalog.byId(u.type);
        const int frame = desc
            ? br::unitFrameIndex(*desc, 0, (ticks / desc->stepTicks) % desc->steps, false)
            : 0;
        const SDL_FRect dst{px - (uh - scale) / 2.0f, py + scale - uh, uh, uh};
        const SDL_FRect src = units.srcRect(u.type, frame);
        SDL_RenderTexture(ren, unitTex, &src, &dst);
    }
    for (int side = 0; side < 4; ++side)
        if (SDL_Texture* t = units.texture(side))
            SDL_SetTextureColorMod(t, 255, 255, 255);

    // Подсветка выбранного объекта (кнопка «Удалить»/Del работают с ним).
    if (gEdit.mode == ModeUnits && gEdit.selectedUnit >= 0 &&
        gEdit.selectedUnit < int(map.units.size())) {
        const br::UnitRecord& u =
            map.units[std::size_t(gEdit.selectedUnit)];
        const SDL_FRect r{float(u.x) * scale - cam.x + offX,
                          float(u.y) * scale - cam.y + offY, scale, scale};
        drawZoneFrame(ren, r, SDL_Color{255, 225, 60, 255}, 2.5f, 28);
    }
    if (gEdit.mode == ModeBuildings && gEdit.selectedBuildingX >= 0 &&
        gEdit.selectedBuildingY >= 0) {
        const int tile = map.tile(std::uint16_t(gEdit.selectedBuildingX),
                                  std::uint16_t(gEdit.selectedBuildingY));
        const int bsize = buildingSizeForTile(tile);
        if (bsize > 0) {
            const int x0 = gEdit.selectedBuildingX - 1;
            const int y0 = gEdit.selectedBuildingY - 1;
            const int w = bsize >= 3 ? 3 : 2;
            const SDL_FRect r{float(x0) * scale - cam.x + offX,
                              float(y0) * scale - cam.y + offY,
                              float(w) * scale, float(w) * scale};
            drawZoneFrame(ren, r, SDL_Color{255, 225, 60, 255}, 3.0f, 22);
        }
    }

    if (gEdit.imguiShell) {
        SDL_SetRenderViewport(ren, nullptr);
        SDL_SetRenderClipRect(ren, nullptr);
        return;
    }

    // Панель.
    const SDL_FRect panel{float(kWidth - kPanel), 0.0f, float(kPanel), float(kHeight)};
    SDL_SetRenderDrawColor(ren, 32, 34, 44, 255);
    SDL_RenderFillRect(ren, &panel);
    drawRightTabs(ren, gFont);

    // Контекстное превью активного инструмента.
    const SDL_FRect preview{float(kWidth - kPanel + 20), 34.0f, 84.0f, 84.0f};
    SDL_SetRenderDrawColor(ren, 22, 24, 32, 255);
    SDL_RenderFillRect(ren, &preview);
    if (gEdit.mode == ModeUnits) {
        if (const br::UnitSprite* d = catalog.byId(gEdit.unitType)) {
            SDL_Texture* tex = units.texture(gEdit.unitSide);
            SDL_SetTextureColorMod(tex, 255, 255, 255);
            const SDL_FRect src = units.srcRect(d->id, 0);
            SDL_RenderTexture(ren, tex, &src, &preview);
        }
    } else if (gEdit.mode == ModeBuildings && gEdit.buildType >= 0 &&
               gEdit.buildType < int(gBuildings.size())) {
        const SDL_FRect src =
            atlas.srcRect(gBuildings[std::size_t(gEdit.buildType)].center);
        SDL_RenderTexture(ren, atlas.texture(), &src, &preview);
    } else if (gEdit.mode == ModeZones || gEdit.mode == ModeTriggers) {
        if (gFont.valid())
            gFont.draw(ren, preview.x + 10.0f, preview.y + 38.0f, 1,
                       gEdit.mode == ModeZones ? "ЗОНЫ" : "ТРИГГЕРЫ",
                       SDL_Color{150, 210, 255, 255});
    } else {
        const SDL_FRect src = atlas.srcRect(gEdit.brush);
        SDL_RenderTexture(ren, atlas.texture(), &src, &preview);
    }
    SDL_SetRenderDrawColor(ren, 200, 200, 200, 255);
    SDL_RenderRect(ren, &preview);
    if (gFont.valid())
        gFont.draw(ren, float(kWidth - kPanel + 12), 130.0f, 1,
                   "F1 - справка", SDL_Color{150, 210, 255, 255});

    // Палитра: в режиме местности — тайлы, в режиме юнитов — типы юнитов.
    SDL_FRect pal;
    paletteRect(pal);
    SDL_SetRenderDrawColor(ren, 22, 24, 32, 255);
    SDL_RenderFillRect(ren, &pal);

    if (gEdit.rightTab == RightTab::Palette) {
    if (gEdit.mode == 0) {
        for (int i = 0; i < kPalCols * kPalRows; ++i) {
            const std::size_t vi = std::size_t(gEdit.paletteFirst) +
                                   std::size_t(i);
            if (vi >= gValidTiles.size()) break;
            const int t = gValidTiles[vi];
            const int col = i % kPalCols;
            const int row = i / kPalCols;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
            if (t == gEdit.brush) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
        }
    } else if (gEdit.mode == 2) {
        // Здания: показываем центральные тайлы.
        for (int b = 0; b < buildingCount(); ++b) {
            const int col = b % kPalCols;
            const int row = b / kPalCols;
            if (row >= kPalRows) break;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            const SDL_FRect src = atlas.srcRect(gBuildings[std::size_t(b)].center);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
            if (b == gEdit.buildType) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
        }
    } else if (gEdit.mode == 1) {
        int slot = 0;
        for (const br::UnitSprite& us : catalog.units) {
            const int t = us.id;
            const int col = slot % kPalCols;
            const int row = slot / kPalCols;
            ++slot;
            if (row >= kPalRows) break;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            const SDL_FRect src = units.srcRect(t, 0);
            SDL_Texture* palTex = units.texture(gEdit.unitSide);
            SDL_SetTextureColorMod(palTex, 255, 255, 255);
            SDL_RenderTexture(ren, palTex, &src, &dst);
            if (t == gEdit.unitType) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
        }
        for (int side = 0; side < 4; ++side)
            if (SDL_Texture* t = units.texture(side))
                SDL_SetTextureColorMod(t, 255, 255, 255);
    } else if (gFont.valid()) {
        const std::size_t count = gEdit.mode == 3
                                      ? gEdit.doc.mission.zones.size()
                                      : gEdit.doc.mission.triggers.size();
        const int selected = gEdit.mode == 3 ? gEdit.selectedZone
                                             : gEdit.selectedTrigger;
        for (std::size_t i = 0;
             i < count && i < std::size_t(kPalCols * kPalRows); ++i) {
            const int col = int(i) % kPalCols;
            const int row = int(i) / kPalCols;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            SDL_SetRenderDrawColor(ren, 50, 62, 82, 255);
            SDL_RenderFillRect(ren, &dst);
            if (int(i) == selected) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
            const int id = gEdit.mode == 3
                               ? gEdit.doc.mission.zones[i].id
                               : gEdit.doc.mission.triggers[i].id;
            gFont.draw(ren, dst.x + 3.0f, dst.y + 7.0f, 2,
                       std::to_string(id), SDL_Color{230, 232, 240, 255});
        }
    }
    } else {
        drawRightTabContent(ren, gFont, pal);
    }

    // Свойства миссии.
    // Каждая строка — кнопка: клик меняет значение.
    if (gMetaOk && gFont.valid()) {
        SDL_FRect rows[4];
        propertyRects(rows);

        const std::string setName = getString(gTileset, "name");
        const int human = gEdit.doc.mission.human;
        const double musicIndex = getNumber(gMusic, "index", 0);
        const std::string musicMode = getString(gMusic, "mode");

        const std::string texts[4] = {
            "Набор: " + setName,
            std::string("Сторона: ") + (human > 0.5 ? "кунги" : "люди"),
            "Музыка: " + std::to_string(int(musicIndex)),
            std::string("Режим: ") + (musicMode == "auto" ? "авто" : "фикс"),
        };

        for (int i = 0; i < 4; ++i) {
            SDL_SetRenderDrawColor(ren, 44, 47, 60, 255);
            SDL_RenderFillRect(ren, &rows[i]);
            SDL_SetRenderDrawColor(ren, 90, 96, 120, 255);
            SDL_RenderRect(ren, &rows[i]);
            gFont.draw(ren, rows[i].x + 4.0f, rows[i].y + 3.0f, 2, texts[i],
                       SDL_Color{230, 232, 240, 255});
        }
    }

    if (gFont.valid()) {
        const float infoX = float(kWidth - kPanel + 10);
        float infoY = 516.0f;
        const char* modeTitle = "Режим: Местность";
        if (gEdit.mode == 1) modeTitle = "Режим: Юниты";
        else if (gEdit.mode == 2) modeTitle = "Режим: Здания";
        else if (gEdit.mode == 3) modeTitle = "Режим: Зоны";
        else if (gEdit.mode == 4) modeTitle = "Режим: Триггеры";
        gFont.draw(ren, infoX, infoY, 1, modeTitle,
                   SDL_Color{150, 210, 255, 255});
        infoY += 16.0f;
        if (gEdit.mode == 0) {
            gFont.draw(ren, infoX, infoY, 1,
                       "Тайл: " + std::to_string(gEdit.brush),
                       SDL_Color{230, 232, 240, 255});
            infoY += 14.0f;
            gFont.draw(ren, infoX, infoY, 1,
                       "G заливка  Shift+ЛКМ выбор",
                       SDL_Color{150, 200, 170, 255});
        } else if (gEdit.mode == 1) {
            if (const br::UnitSprite* d = catalog.byId(gEdit.unitType)) {
                gFont.draw(ren, infoX, infoY, 1,
                           d->name + " (" + std::to_string(d->id) + ")",
                           SDL_Color{255, 230, 110, 255});
                infoY += 14.0f;
                gFont.draw(ren, infoX, infoY, 1,
                           "Скор: " + std::to_string(d->moveSpeed) +
                               "  Сторона: " +
                               std::to_string(gEdit.unitSide),
                           SDL_Color{210, 215, 230, 255});
                infoY += 14.0f;
                gFont.draw(ren, infoX, infoY, 1,
                           "I уровень  O направление",
                           SDL_Color{150, 200, 170, 255});
            }
        } else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                   gEdit.buildType < buildingCount()) {
            const BuildingBrush& bb =
                gBuildings[std::size_t(gEdit.buildType)];
            gFont.draw(ren, infoX, infoY, 1,
                       bb.name + " (" + std::to_string(bb.size) + "x" +
                           std::to_string(bb.size) + ")",
                       SDL_Color{255, 230, 110, 255});
        } else if (gEdit.mode == 3) {
            if (gEdit.selectedZone >= 0 &&
                gEdit.selectedZone < int(gEdit.doc.mission.zones.size())) {
                const br::Zone& z = gEdit.doc.mission.zones[
                    std::size_t(gEdit.selectedZone)];
                std::string title =
                    "Зона " + std::to_string(z.id);
                if (!z.name.empty()) title += ": " + z.name;
                gFont.draw(ren, infoX, infoY, 1,
                           gFont.fitText(title, float(kPanel - 20), 1),
                           SDL_Color{255, 230, 110, 255});
                infoY += 14.0f;
                gFont.draw(ren, infoX, infoY, 1,
                           std::to_string(z.x) + "," +
                               std::to_string(z.y) + " " +
                               std::to_string(z.w) + "x" +
                               std::to_string(z.h) + " ст." +
                               std::to_string(z.side),
                           SDL_Color{210, 215, 230, 255});
                infoY += 14.0f;
            }
            gFont.draw(ren, infoX, infoY, 1, "ЛКМ протяжка  R сторона",
                       SDL_Color{150, 200, 170, 255});
        } else if (gEdit.mode == 4) {
            if (gEdit.selectedTrigger >= 0 &&
                gEdit.selectedTrigger <
                    int(gEdit.doc.mission.triggers.size())) {
                const br::Trigger& t = gEdit.doc.mission.triggers[
                    std::size_t(gEdit.selectedTrigger)];
                gFont.draw(ren, infoX, infoY, 1,
                           "Триггер " + std::to_string(t.id) + ": " +
                               triggerWhenName(t.when),
                           SDL_Color{255, 230, 110, 255});
                infoY += 14.0f;
                gFont.draw(ren, infoX, infoY, 1,
                           std::string(triggerThenName(t.then)) + " з" +
                               std::to_string(t.zone) + " с" +
                               std::to_string(t.side) + " к" +
                               std::to_string(t.count) + " т" +
                               std::to_string(t.ticks),
                           SDL_Color{210, 215, 230, 255});
                infoY += 14.0f;
            }
            gFont.draw(ren, infoX, infoY, 1, "Insert добавить  Q/E/Z/R/C/T",
                       SDL_Color{150, 200, 170, 255});
        }
    }

    // Маркер «грязно» — точка в правом верхнем углу панели.
    if (gEdit.doc.dirty) {
        const SDL_FRect dot{float(kWidth - 24), 18.0f, 12.0f, 12.0f};
        SDL_SetRenderDrawColor(ren, 255, 160, 0, 255);
        SDL_RenderFillRect(ren, &dot);
    }

    // Файловые кнопки, имя файла, строка состояния и окно подтверждения.
    drawTopBar(ren, gFont);
    files.drawPanel(ren, gFont, gEdit.doc.status);
    files.drawModal(ren, gFont);
    if (gEdit.textOpen)
        ed::drawTextEditOverlay(ren, gFont, gEdit.textTitle,
                                gEdit.textBuffer, gEdit.textError);
    else if (gEdit.resizeOpen)
        ed::drawResizeOverlay(ren, gFont, int(map.width),
                              int(map.height), gEdit.resizeW,
                              gEdit.resizeH, gEdit.resizeMessage);
    else if (gEdit.problemsOpen)
        ed::drawProblemsOverlay(ren, gFont, gEdit.problems);
    else if (gEdit.helpOpen)
        ed::drawHelpOverlay(ren, gFont);
}

}  // namespace

void drawEditorScene(SDL_Renderer* ren, br::TileAtlas& atlas,
                     const br::BuildingFrames& frames, br::UnitAtlas& units,
                     const br::UnitCatalog& catalog, const br::MapData& map,
                     const Camera& cam, std::uint64_t animationMs, int ticks,
                     const FileOps& files) {
    drawScene(ren, atlas, frames, units, catalog, map, cam, animationMs, ticks,
              files);
}

}  // namespace ed
