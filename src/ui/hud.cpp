// ui/hud — интерфейс: панели, верхняя строка и нижняя панель.
#include "ui/hud.h"
#include "ui/hud_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/tech.h"
#include "ui/ui_config.h"
#include "ui/hud_minimap.h"

PanelFrame panelFrame(int viewW, int viewH) {
    const UiPanel& panel = gUi.panel;
    // Постоянный масштаб панели при любом разрешении: растёт только обзор
    // карты. Логический пиксель уже имеет постоянный физический размер
    // (kWidth/kHeight поделены на dpi * uiScale), поэтому панель не должна
    // тянуться за высотой окна.
    const float s = (viewH >= 600) ? 3.0f : 2.0f;
    PanelFrame pf;
    pf.scale = s;
    pf.w = float(panel.spriteWidth) * s;
    pf.h = float(panel.spriteHeight) * s;
    pf.x = float(viewW) - pf.w;
    const float freeY = std::max(0.0f, float(viewH) - pf.h);
    pf.y = freeY * 0.62f;
    return pf;
}

SDL_FRect gameViewportRect(int viewW, int viewH) {
    const float w = std::max(64.0f, panelFrame(viewW, viewH).x);
    const float h = std::max(64.0f, float(viewH - gUi.bottom.height));
    return SDL_FRect{0.0f, 0.0f, w, h};
}

namespace {

// Сколько иконок отряда помещается слева от блока здания при данной ширине
// экрана. Ширина блока здания задана долей buildingX от ui.json.
int squadIconCapacity(int viewW) {
    const UiBottom& bottom = gUi.bottom;
    const float step = float(bottom.squadSize + bottom.squadGap);
    if (step <= 0.0f) return 1;
    const float left = float(bottom.squadX);
    const float right = float(viewW) * bottom.buildingX;
    return std::max(1, int((right - left) / step));
}

}  // namespace

SquadView squadView(const br::SimState& sim, const std::vector<int>& selection,
                    int viewW, int scroll) {
    SquadView out;
    out.capacity = squadIconCapacity(viewW);
    std::vector<int> live;
    live.reserve(selection.size());
    for (int id : selection) {
        const br::UnitState* u = sim.findUnit(id);
        if (u && u->alive) live.push_back(id);
    }
    out.liveCount = int(live.size());
    const int maxScroll = std::max(0, out.liveCount - out.capacity);
    out.scroll = std::clamp(scroll, 0, maxScroll);
    out.visibleCount = std::min(out.capacity, out.liveCount - out.scroll);
    for (int i = 0; i < out.visibleCount; ++i)
        out.ids.push_back(live[std::size_t(out.scroll + i)]);
    return out;
}



// Грузит панель (panel.png, вырезан из WBAR) и лист пиктограмм (WHUMBUTT).
//
// Вход: ren. Выход: true, если панель загружена.
bool loadHudTextures(SDL_Renderer* ren, HudState& hud) {
    // Повторный вызов не должен терять уже загруженные текстуры: иначе
    // каждый вызов (пересоздание рендерера, повторная инициализация UI)
    // оставлял бы три текстуры висеть.
    if (hud.panelTex) {
        SDL_DestroyTexture(hud.panelTex);
        hud.panelTex = nullptr;
    }
    if (hud.btnSheet) {
        SDL_DestroyTexture(hud.btnSheet);
        hud.btnSheet = nullptr;
    }
    if (hud.btnSheetOrc) {
        SDL_DestroyTexture(hud.btnSheetOrc);
        hud.btnSheetOrc = nullptr;
    }
    if (hud.resTilesTex) {
        SDL_DestroyTexture(hud.resTilesTex);
        hud.resTilesTex = nullptr;
    }
    bool panelOk = false;
    if (SDL_Surface* panelSurf = SDL_LoadPNG(gUi.panel.sprite.c_str())) {
        hud.panelTex = SDL_CreateTextureFromSurface(ren, panelSurf);
        SDL_DestroySurface(panelSurf);
        if (hud.panelTex) SDL_SetTextureScaleMode(hud.panelTex, SDL_SCALEMODE_NEAREST);
        panelOk = hud.panelTex != nullptr;
        std::printf("панель: %s\n", panelOk ? "загружена из WBAR" : SDL_GetError());
    } else {
        std::printf("панель: %s\n", SDL_GetError());
    }

    if (SDL_Surface* bs = SDL_LoadPNG(gUi.panel.buttonsSheet.c_str())) {
        hud.btnSheet = SDL_CreateTextureFromSurface(ren, bs);
        SDL_DestroySurface(bs);
        if (hud.btnSheet) SDL_SetTextureScaleMode(hud.btnSheet, SDL_SCALEMODE_NEAREST);
        std::printf("кнопки: лист пиктограмм %s\n",
                    hud.btnSheet ? "загружен" : "не загружен");
    }
    // Кунги используют свой лист пиктограмм (в частности, свой щит).
    if (SDL_Surface* bo =
            SDL_LoadPNG("assets/sprites/ui/buttons_orc.png")) {
        hud.btnSheetOrc = SDL_CreateTextureFromSurface(ren, bo);
        SDL_DestroySurface(bo);
        if (hud.btnSheetOrc)
            SDL_SetTextureScaleMode(hud.btnSheetOrc, SDL_SCALEMODE_NEAREST);
    }

    if (!gUi.panel.resourcesBar.sprite.empty()) {
        if (SDL_Surface* rs =
                SDL_LoadPNG(gUi.panel.resourcesBar.sprite.c_str())) {
            hud.resTilesTex = SDL_CreateTextureFromSurface(ren, rs);
            SDL_DestroySurface(rs);
            if (hud.resTilesTex)
                SDL_SetTextureScaleMode(hud.resTilesTex, SDL_SCALEMODE_NEAREST);
        }
    }
    return panelOk;
}

void destroyHudTextures(HudState& hud) {
    if (hud.panelTex) SDL_DestroyTexture(hud.panelTex);
    if (hud.btnSheet) SDL_DestroyTexture(hud.btnSheet);
    if (hud.btnSheetOrc) SDL_DestroyTexture(hud.btnSheetOrc);
    if (hud.resTilesTex) SDL_DestroyTexture(hud.resTilesTex);
    br::ui::destroyBriefingTexture();
    destroyMinimapResources();
    hud.panelTex = nullptr;
    hud.btnSheet = nullptr;
    hud.btnSheetOrc = nullptr;
    hud.resTilesTex = nullptr;
}

// Рисует подсказку и сведения о выделенном юните.
//
// Логика: вверху слева — строка управления, ниже — тип, здоровье и действие
// выделенного юнита. Если ничего не выделено, показывается только подсказка.
//
// Вход: ren; font — шрифт игры; sim — состояние; selectedId; catalog, rules.

std::string hudHealthManaText(const br::UnitState& u,
                              const br::UnitStats* stats, int maxMana) {
    const int maxHp = (stats && stats->health > 0) ? stats->health : 0;
    const bool hasMana = stats && stats->mana > 0;
    const int manaMax = hasMana ? std::max(0, maxMana) : 0;
    const int mana = hasMana ? u.mana : 0;
    return "здоровье " + std::to_string(u.hp) + "/" +
           std::to_string(maxHp) + ", мана " + std::to_string(mana) +
           "/" + std::to_string(manaMax);
}

void drawHud(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
             const std::vector<int>& selection, const br::UnitCatalog& catalog,
             const br::Rules& rules, int groupIndex, int playerSide,
             const std::string& hoverText, int maxMana) {
    (void)playerSide;
    // Сначала собираем строки, потом рисуем подложку: карта бывает и
    // светлой, и цветной, поэтому текст кладём на полупрозрачное тёмное
    // поле — иначе белые буквы пропадают на белой бумаге тайлов.
    const int selectedId = selection.empty() ? -1 : selection.front();
    const br::UnitState* u = sim.findUnit(selectedId);

    if (!u && hoverText.empty()) return;

    std::string info;
    if (u) {
        std::string name = "юнит " + std::to_string(u->id);
        if (sim.bossPatched && u->type == 15) {
            name = "Талабрук (" + std::to_string(u->id) + ")";
        } else if (const br::UnitSprite* sp = catalog.byId(u->type)) {
            name = sp->name + " (" + std::to_string(u->id) + ")";
        }

        std::string action;
        switch (u->action) {
            case br::UnitAction::Idle: action = "стоит"; break;
            case br::UnitAction::Move: action = "идёт"; break;
            case br::UnitAction::Attack: action = "в бою"; break;
            case br::UnitAction::Dying: action = "умирает"; break;
            case br::UnitAction::Raise: action = "оживляет"; break;
            case br::UnitAction::Harvest: action = "добывает"; break;
            case br::UnitAction::Build: action = "строит"; break;
            case br::UnitAction::Repair: action = "чинит"; break;
            default: action = "мёртв"; break;
        }

        const br::UnitStats* stats = rules.unit(u->type);
        info = name + ", " + hudHealthManaText(*u, stats, maxMana) + ", " +
               action;
        if (selection.size() > 1)
            info += ", выделено " + std::to_string(selection.size());
        if (groupIndex >= 0)
            info += ", группа " + std::to_string((groupIndex + 1) % 10);
    }

    const int wInfo = info.empty() ? 0 : font.textWidth(info, 1);
    const int wHover = hoverText.empty() ? 0 : font.textWidth(hoverText, 1);
    const int width = std::max(wInfo, wHover) + 12;

    const bool twoLines = (!info.empty() && !hoverText.empty());
    const float panelH = twoLines ? 34.0f : 18.0f;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 150);
    const SDL_FRect panel{4.0f, 6.0f, float(width), panelH};
    SDL_RenderFillRect(ren, &panel);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    if (!info.empty()) {
        font.draw(ren, 8.0f, 10.0f, 1, info, SDL_Color{255, 255, 96, 255});
    }

    if (!hoverText.empty()) {
        font.draw(ren, 8.0f, twoLines ? 26.0f : 10.0f, 1, hoverText,
                  SDL_Color{210, 240, 200, 255});
    }
}





// ---- Панель команд (как в оригинале) ----
//
// Логика оригинала (WLIG.ASM, BUTval/bVhome):
//   * у крестьянина — иконки построек (vpTAB1/vpTAB2);
//   * у лесопилки — исследование лучников, у кузни — клинок и щиты,
//     у конюшни — кони, у церкви и башни — заклинания;
//   * у базы и крепости — найм войск;
//   * у дворца и хаты кнопок нет.
//
// Иконка берётся из тайла здания, цена подписывается под ней.


// Нижняя панель: отряд слева, сведения о здании справа.
//
// Логика:
//   1. Тёмная полоса на всю ширину, высотой 64 px.
//   2. Слева — видимые иконки выделенных (сколько помещается по ширине):
//      кадр спрайта, полоска здоровья, номер группы. Если отряд шире
//      панели, колесо мыши листает его страницами (см. squadView).
//   3. Справа — имя и прочность выбранного здания, очередь производства.
//
// Вход: ren; font — шрифт; sim; selection; catalog; rules; units — атлас
//   спрайтов (для иконок); selectedBuilding — id здания или -1.
void drawUi(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
            const std::vector<int>& selection, const br::UnitCatalog& catalog,
            const br::Rules& rules, br::UnitAtlas& units, int selectedBuilding,
            const br::Content* contentRef, br::TileAtlas* tileAtlasRef,
            int playerSide, HudState& hud,
            const br::FogState* fog,
            const br::KeyConfig* keys,
            const UiContext& ctx) {
    (void)catalog;
    const UiBottom& bottom = gUi.bottom;
    const float panelY = float(ctx.viewH - bottom.height);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 185);
    const SDL_FRect bar{0.0f, panelY, float(ctx.viewW), float(bottom.height)};
    SDL_RenderFillRect(ren, &bar);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    // Отряд.
    const SquadView squad = squadView(sim, selection, ctx.viewW, ctx.squadScroll);
    int shown = 0;
    for (int id : squad.ids) {
        const br::UnitState* u = sim.findUnit(id);
        if (!u) continue;
        const float step = float(bottom.squadSize + bottom.squadGap);
        const float x0 = float(bottom.squadX) + float(shown) * step;
        const SDL_FRect cell{x0, panelY + float(bottom.squadY),
                             float(bottom.squadSize), float(bottom.squadSize)};
        SDL_SetRenderDrawColor(ren, 45, 45, 45, 255);
        SDL_RenderFillRect(ren, &cell);
        const SDL_FRect src = units.srcRect(u->type, 0);
        SDL_RenderTexture(ren, units.texture(u->owner), &src, &cell);

        const br::UnitStats* st = rules.unit(u->type);
        const float maxHp = (st && st->health > 0) ? float(st->health) : 1.0f;
        const float ratio = SDL_clamp(float(u->hp) / maxHp, 0.0f, 1.0f);
        SDL_SetRenderDrawColor(ren, 30, 30, 30, 255);
        const SDL_FRect hpBack{x0, panelY + float(bottom.hpY),
                               float(bottom.squadSize), float(bottom.hpH)};
        SDL_RenderFillRect(ren, &hpBack);
        SDL_SetRenderDrawColor(ren, 70, 200, 90, 255);
        const SDL_FRect hp{x0, panelY + float(bottom.hpY),
                           float(bottom.squadSize) * ratio, float(bottom.hpH)};
        SDL_RenderFillRect(ren, &hp);

        const int g =
            (ctx.unitGroupIndex && u->id >= 0 &&
             std::size_t(u->id) < ctx.unitGroupIndex->size())
                ? (*ctx.unitGroupIndex)[std::size_t(u->id)]
                : -1;
        if (g >= 0) {
            const std::string gStr = std::to_string((g + 1) % 10);
            const float gx = x0 + float(bottom.squadSize) -
                             float(font.textWidth(gStr, 1)) - 1.0f;
            const float gy = panelY + float(bottom.squadY + bottom.squadSize) -
                             float(br::FontAtlas::textHeight(1)) - 1.0f;
            font.draw(ren, gx, gy, 1, gStr,
                      SDL_Color{255, 230, 60, 255});
        }
        ++shown;
    }
    if (squad.ids.empty())
        font.draw(ren, float(bottom.textX), panelY + 24.0f, 1, "отряд не выбран",
                  SDL_Color{150, 150, 150, 255});
    else {
        std::string info =
            "выбрано " + std::to_string(selection.size());
        if (squad.liveCount > squad.capacity) {
            info += " (" + std::to_string(squad.scroll + 1) + "–" +
                    std::to_string(squad.scroll + squad.visibleCount) + ")";
        }
        font.draw(ren, float(bottom.textX),
                  panelY + float(bottom.hpY + bottom.hpH) + 3.0f, 1,
                  info,
                  SDL_Color{150, 150, 150, 255});
    }

    // Здание.
    const float bx0 = float(ctx.viewW) * bottom.buildingX;
    auto clearQueueUi = [&]() {
        hud.queueRects.clear();
        hud.queueRectIndexes.clear();
        hud.queueActionRects.clear();
        hud.queueStripRect = SDL_FRect{0.0f, 0.0f, 0.0f, 0.0f};
        hud.queueBuildingId = -1;
        hud.queueScroll = 0;
        hud.queuePage = 1;
        hud.queueHoverIndex = -1;
        hud.queueSelectedIndex = -1;
        hud.queueSelectedType = -1;
        hud.queueSelectionSnapshot.clear();
    };
    if (selectedBuilding >= 0) {
        const br::BuildingState* b = sim.findBuilding(selectedBuilding);
        if (b && b->alive) {
            if (hud.queueBuildingId != b->id) {
                hud.queueScroll = 0;
                hud.queueHoverIndex = -1;
                hud.queueActionRects.clear();
                hud.queueSelectedIndex = -1;
                hud.queueSelectedType = -1;
                hud.queueSelectionSnapshot.clear();
                hud.queueBuildingId = b->id;
            }
            if (hud.queueSelectedIndex >= 0) {
                const int si = hud.queueSelectedIndex;
                const bool valid =
                    std::size_t(si) < b->queue.size() &&
                    b->queue[std::size_t(si)] == hud.queueSelectedType &&
                    hud.queueSelectionSnapshot == b->queue;
                if (!valid) {
                    hud.queueSelectedIndex = -1;
                    hud.queueSelectedType = -1;
                    hud.queueSelectionSnapshot.clear();
                }
            }
            const br::BuildingInfo* bi = rules.building(b->type);
            const std::string name = bi ? bi->name : ("здание " + std::to_string(b->type));
            const float queueLeft = float(ctx.viewW) * bottom.queueX;
            const float infoMaxW =
                std::max(40.0f, queueLeft - bx0 - 6.0f);
            font.draw(ren, bx0, panelY + 6.0f, 1,
                      font.fitText(name, infoMaxW, 1), SDL_Color{255, 255, 255, 255});
            font.draw(ren, bx0, panelY + 22.0f, 1,
                      font.fitText("прочность " + std::to_string(b->hp) +
                                       (bi ? " из " + std::to_string(bi->health)
                                           : ""),
                                   infoMaxW, 1),
                      SDL_Color{200, 200, 120, 255});
            std::string state;
            if (b->buildProgress > 0)
                state = "строится, осталось " + std::to_string(b->buildProgress);
            else if (b->produceType >= 0) {
                const br::UnitStats* ust = rules.unit(b->produceType);
                state = "готовится " + (ust ? ust->name : std::string("юнит")) +
                        ", осталось " + std::to_string(b->produceTicksLeft);
            } else if (!b->queue.empty()) {
                state = "очередь ждёт оплаты";
            } else {
                state = "готово, очередь пуста";
            }
            font.draw(ren, bx0, panelY + 38.0f, 1,
                      font.fitText(state, infoMaxW, 1),
                      SDL_Color{150, 200, 255, 255});
            font.draw(ren, bx0, panelY + 52.0f, 1,
                      "ЛКМ — заказ +1, Shift+ЛКМ — +5, ПКМ — отмена",
                      SDL_Color{140, 140, 140, 255});

            // Полоса очереди: текущий заказ (с прогрессом) + ожидающие.
            const int activeCount = b->produceType >= 0 ? 1 : 0;
            const int total = activeCount + int(b->queue.size());
            hud.queueRects.clear();
            hud.queueRectIndexes.clear();
            hud.queueActionRects.clear();
            hud.queueStripRect = SDL_FRect{0.0f, 0.0f, 0.0f, 0.0f};
            if (total > 0) {
                const float stepQ =
                    float(bottom.queueSize + bottom.queueGap);
                const float rightQ =
                    panelFrame(ctx.viewW, ctx.viewH).x - 6.0f;
                const int capacity = stepQ > 0.0f
                                         ? std::max(0, int((rightQ - queueLeft +
                                                            float(bottom.queueGap)) /
                                                           stepQ))
                                         : 0;
                if (capacity > 0 && bottom.queueSize > 0) {
                    int slots = capacity;
                    const bool overflow = total > capacity;
                    if (overflow && capacity >= 4) --slots;   // место под «+N»
                    slots = std::max(1, slots);
                    const int maxScroll = std::max(0, total - slots);
                    if (hud.queueSelectedIndex >= 0) {
                        const int selectedVisual =
                            activeCount + hud.queueSelectedIndex;
                        if (selectedVisual < hud.queueScroll)
                            hud.queueScroll = selectedVisual;
                        else if (selectedVisual >=
                                 hud.queueScroll + slots)
                            hud.queueScroll = selectedVisual - slots + 1;
                    }
                    hud.queueScroll = std::clamp(hud.queueScroll, 0, maxScroll);
                    const int start = hud.queueScroll;
                    const int visible = std::min(slots, total - start);
                    hud.queuePage = std::max(1, slots);
                    hud.queueStripRect =
                        SDL_FRect{queueLeft, panelY + float(bottom.queueY),
                                  float(slots) * stepQ - float(bottom.queueGap),
                                  float(bottom.queueSize)};

                    float mx = 0.0f;
                    float my = 0.0f;
                    const bool hasCursor =
                        br::ui::getMouseRenderCoords(ren, mx, my);
                    int newHover = -1;
                    if (hasCursor) {
                        for (int i = 0; i < visible; ++i) {
                            const int visual = start + i;
                            if (visual < activeCount) continue;
                            const SDL_FRect r{
                                queueLeft + float(i) * stepQ,
                                panelY + float(bottom.queueY),
                                float(bottom.queueSize),
                                float(bottom.queueSize)};
                            if (mx >= r.x && mx <= r.x + r.w &&
                                my >= r.y && my <= r.y + r.h)
                                newHover = visual - activeCount;
                        }
                    }

                    for (int i = 0; i < visible; ++i) {
                        const int visual = start + i;
                        const bool active = visual < activeCount;
                        const int waitIndex = active ? -1 : visual - activeCount;
                        const bool selected =
                            !active && waitIndex == hud.queueSelectedIndex;
                        const int type =
                            active ? b->produceType
                                   : b->queue[std::size_t(waitIndex)];
                        const SDL_FRect r{
                            queueLeft + float(i) * stepQ,
                            panelY + float(bottom.queueY),
                            float(bottom.queueSize),
                            float(bottom.queueSize)};
                        SDL_SetRenderDrawColor(ren, 18, 22, 30, 245);
                        SDL_RenderFillRect(ren, &r);
                        SDL_SetRenderDrawColor(
                            ren, active ? 180 : 95,
                            active ? 150 : 95, active ? 55 : 105, 255);
                        SDL_RenderRect(ren, &r);
                        if (type >= 0) {
                            const SDL_FRect src = units.srcRect(type, 0);
                            const SDL_FRect iconR{r.x + 2.0f, r.y + 2.0f,
                                                 r.w - 4.0f, r.h - 4.0f};
                            SDL_RenderTexture(ren, units.texture(b->owner),
                                              &src, &iconR);
                        }
                        if (active) {
                            const br::UnitStats* ust = rules.unit(type);
                            const int totalHire =
                                (ust && ust->hireTicks > 0) ? ust->hireTicks
                                                            : 100;
                            const float prog = std::clamp(
                                1.0f - float(b->produceTicksLeft) /
                                           float(totalHire),
                                0.0f, 1.0f);
                            const float barY = r.y + r.h - 5.0f;
                            SDL_SetRenderDrawColor(ren, 25, 25, 28, 255);
                            const SDL_FRect bg{r.x + 2.0f, barY, r.w - 4.0f,
                                               3.0f};
                            SDL_RenderFillRect(ren, &bg);
                            SDL_SetRenderDrawColor(ren, 70, 220, 90, 255);
                            const SDL_FRect fill{r.x + 2.0f, barY,
                                                 (r.w - 4.0f) * prog, 3.0f};
                            SDL_RenderFillRect(ren, &fill);
                            SDL_SetRenderDrawColor(ren, 255, 230, 60, 255);
                            SDL_RenderRect(ren, &r);
                        } else {
                            hud.queueRects.push_back(r);
                            hud.queueRectIndexes.push_back(waitIndex);
                            if (selected) {
                                SDL_SetRenderDrawColor(ren, 70, 220, 255, 255);
                                SDL_RenderRect(ren, &r);
                                const SDL_FRect inner{r.x + 2.0f, r.y + 2.0f,
                                                      r.w - 4.0f, r.h - 4.0f};
                                SDL_RenderRect(ren, &inner);
                            } else if (waitIndex == newHover) {
                                SDL_SetRenderDrawColor(ren, 255, 230, 60, 255);
                                SDL_RenderRect(ren, &r);
                            }
                        }
                    }

                    if (overflow && capacity >= 4) {
                        const int hiddenToRight =
                            total - start - visible;
                        if (hiddenToRight > 0) {
                            const std::string rem =
                                "+" + std::to_string(hiddenToRight);
                            const float tx = queueLeft +
                                             float(visible) * stepQ + 4.0f;
                            font.draw(ren, tx, panelY + 24.0f, 1, rem,
                                      SDL_Color{220, 200, 120, 255});
                        }
                    }

                    hud.queueHoverIndex = newHover;
                    if (hud.queueSelectedIndex >= 0) {
                        constexpr float kButton = 24.0f;
                        constexpr float kGap = 4.0f;
                        const float totalW =
                            3.0f * kButton + 2.0f * kGap;
                        const float ax = std::clamp(
                            queueLeft, 0.0f,
                            std::max(0.0f, rightQ - totalW));
                        const float ay =
                            panelY + float(bottom.queueY) - kButton - 6.0f;
                        const SDL_FRect backdrop{
                            ax - 3.0f, ay - 3.0f, totalW + 6.0f,
                            kButton + 6.0f};
                        SDL_SetRenderDrawColor(ren, 12, 14, 20, 240);
                        SDL_RenderFillRect(ren, &backdrop);
                        const bool canFront = hud.queueSelectedIndex > 0;
                        const bool canEnd =
                            hud.queueSelectedIndex + 1 < int(b->queue.size());
                        for (int a = 0; a < 3; ++a) {
                            const SDL_FRect br{
                                ax + float(a) * (kButton + kGap), ay,
                                kButton, kButton};
                            const bool enabled =
                                a == 0 ? canFront
                                       : (a == 1 ? canEnd : true);
                            const bool hovered =
                                hasCursor && mx >= br.x &&
                                mx <= br.x + br.w && my >= br.y &&
                                my <= br.y + br.h;
                            if (!enabled)
                                SDL_SetRenderDrawColor(ren, 28, 30, 36, 255);
                            else if (hovered)
                                SDL_SetRenderDrawColor(ren, 90, 82, 42, 255);
                            else
                                SDL_SetRenderDrawColor(ren, 45, 50, 60, 255);
                            SDL_RenderFillRect(ren, &br);
                            if (!enabled)
                                SDL_SetRenderDrawColor(ren, 95, 100, 110, 255);
                            else if (hovered)
                                SDL_SetRenderDrawColor(ren, 255, 245, 170, 255);
                            else
                                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                            SDL_RenderRect(ren, &br);
                            if (a == 2) {
                                const SDL_FRect xr{
                                    br.x + 6.0f, br.y + 6.0f,
                                    br.w - 12.0f, br.h - 12.0f};
                                SDL_RenderLine(ren, xr.x, xr.y,
                                               xr.x + xr.w, xr.y + xr.h);
                                SDL_RenderLine(ren, xr.x + xr.w, xr.y,
                                               xr.x, xr.y + xr.h);
                            } else {
                                const float cy = br.y + br.h / 2.0f;
                                const float dir = (a == 0) ? -1.0f : 1.0f;
                                const float midx = br.x + br.w / 2.0f;
                                SDL_RenderLine(ren, midx - dir * 5.0f, cy,
                                               midx + dir * 5.0f, cy);
                                SDL_RenderLine(ren, midx + dir * 5.0f, cy,
                                               midx + dir * 1.0f, cy - 4.0f);
                                SDL_RenderLine(ren, midx + dir * 5.0f, cy,
                                               midx + dir * 1.0f, cy + 4.0f);
                            }
                            hud.queueActionRects.push_back(
                                QueueActionRect{br, hud.queueSelectedIndex, a,
                                                enabled});
                        }
                    }
                } else {
                    hud.queueHoverIndex = -1;
                }
            } else {
                hud.queueHoverIndex = -1;
            }
        } else {
            clearQueueUi();
            font.draw(ren, bx0, panelY + 24.0f, 1, "здание не найдено",
                      SDL_Color{150, 150, 150, 255});
        }
    } else {
        clearQueueUi();
        font.draw(ren, bx0, panelY + 24.0f, 1, "здание не выбрано",
                  SDL_Color{120, 120, 120, 255});
    }

    // Правая колонка: спрайт панели, поверх — динамика. Геометрия и цвета
    // из ui.json (gUi), чтобы панель можно было менять без сборки.
    const UiPanel& panel = gUi.panel;
    const PanelFrame pf = panelFrame(ctx.viewW, ctx.viewH);
    const float s = pf.scale;
    const float px0 = pf.x;
    const float py0 = pf.y;

    // Вся правая колонка непрозрачна, включая поля центрирования.
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    const SDL_FRect fullCol{px0, 0.0f, pf.w, float(ctx.viewH)};
    SDL_RenderFillRect(ren, &fullCol);

    if (hud.panelTex) {
        const SDL_FRect dst{px0, py0, pf.w, pf.h};
        SDL_RenderTexture(ren, hud.panelTex, nullptr, &dst);
    } else {
        SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
        const SDL_FRect dst{px0, py0, pf.w, pf.h};
        SDL_RenderFillRect(ren, &dst);
    }

    // Ресурсы игрока: новый блок слева от панели или старый WBAR-вариант.
    const int side = playerSide;
    const bool validPool =
        (side >= 0 && std::size_t(side) < sim.pools.size());
    const int gold = !validPool
                         ? 0
                         : sim.pools[std::size_t(side)].amount(
                               side, sim.pools[std::size_t(side)]
                                         .kindOfRole("money"));
    const int wood = !validPool
                         ? 0
                         : sim.pools[std::size_t(side)].amount(
                               side, sim.pools[std::size_t(side)]
                                         .kindOfRole("wood"));
    const UiResourcesBar& rb = panel.resourcesBar;
    if (rb.enabled) {
        const int digits = !validPool
                               ? 6
                               : sim.pools[std::size_t(side)].digits();
        const std::string goldStr =
            rb.padZeros ? br::ResourcePool::format(gold, digits)
                        : std::to_string(gold);
        const std::string woodStr =
            rb.padZeros ? br::ResourcePool::format(wood, digits)
                        : std::to_string(wood);

        const int tScale = SDL_max(1, rb.textScale);
        const float iconSz = float(rb.iconSize);
        const float textH = float(br::FontAtlas::textHeight(tScale));
        const float rowH = std::max(iconSz, textH);
        const float border = s;
        const float padX = 6.0f;
        const float padY = 4.0f;
        const float iconTextGap = 4.0f;
        const float rowGap = 3.0f;

        const float goldTextW = float(font.textWidth(goldStr, tScale));
        const float woodTextW = float(font.textWidth(woodStr, tScale));
        const float maxTextW = std::max(goldTextW, woodTextW);
        const float contentW =
            border * 2.0f + padX * 2.0f + iconSz + iconTextGap + maxTextW;
        const float boxH = rowH * 2.0f + rowGap + (border + padY) * 2.0f;

        const SDL_FRect mmInner =
            minimapRectOnScreen(gUi.minimap, ctx.viewW, ctx.viewH);
        const SDL_FRect mmOuter{mmInner.x - border, mmInner.y - border,
                                mmInner.w + border * 2.0f,
                                mmInner.h + border * 2.0f};
        const float panelTopY =
            gUi.minimap.enabled ? std::min(py0, mmOuter.y) : py0;

        float boxW = contentW;
        float boxX = 0.0f;
        float boxY = 0.0f;
        if (gUi.minimap.enabled && mmOuter.w > 0.0f &&
            mmOuter.y - boxH + border >= 4.0f) {
            // Плашка приклеена к радару: совпадает по внешнему контуру,
            // а её нижняя рамка смыкается с верхней рамкой радара.
            boxW = std::max(contentW, mmOuter.w);
            boxX = mmOuter.x;
            boxY = mmOuter.y - boxH + border;
        } else if (panelTopY >= boxH + 8.0f && contentW <= pf.w + 24.0f) {
            // Радара нет — плашка прижата к верху панели, а не висит
            // посреди свободного места между панелью и краем экрана.
            boxX = std::min(float(ctx.viewW) - contentW - 4.0f,
                            pf.x + (pf.w - contentW) * 0.5f);
            boxY = std::max(4.0f, panelTopY - boxH - 6.0f);
        } else {
            boxX = std::max(4.0f, px0 - contentW - float(rb.offsetFromPanel));
            boxY = float(rb.y);
        }
        boxX = SDL_clamp(boxX, 4.0f,
                         std::max(4.0f, float(ctx.viewW) - boxW - 2.0f));

        const SDL_FRect box{boxX, boxY, boxW, boxH};
        hud.resourcesBarRect = box;
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 14, 16, 22, 220);
        SDL_RenderFillRect(ren, &box);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

        // Окантовка в стиле боковой панели (толщина pf.scale, светло-серый).
        SDL_SetRenderDrawColor(ren, 184, 184, 184, 255);
        const SDL_FRect bTop{box.x, box.y, box.w, border};
        const SDL_FRect bBot{box.x, box.y + box.h - border, box.w, border};
        const SDL_FRect bLeft{box.x, box.y, border, box.h};
        const SDL_FRect bRight{box.x + box.w - border, box.y, border, box.h};
        SDL_RenderFillRect(ren, &bTop);
        SDL_RenderFillRect(ren, &bBot);
        SDL_RenderFillRect(ren, &bLeft);
        SDL_RenderFillRect(ren, &bRight);

        // Две строки: сверху золото, снизу дерево — выровнены по левому краю
        // рамки.
        const float startX = boxX + border + padX;
        const float row1Y = boxY + border + padY;
        const float row2Y = row1Y + rowH + rowGap;

        if (hud.resTilesTex) {
            const SDL_FRect srcGold{float(rb.goldSrcX), 0.0f,
                                    float(rb.srcSize), float(rb.srcSize)};
            const SDL_FRect dstGold{startX, row1Y + (rowH - iconSz) * 0.5f,
                                    iconSz, iconSz};
            SDL_RenderTexture(ren, hud.resTilesTex, &srcGold, &dstGold);
        }
        font.draw(ren, startX + iconSz + iconTextGap,
                  row1Y + (rowH - textH) * 0.5f, tScale, goldStr,
                  gUi.colors.gold);

        if (hud.resTilesTex) {
            const SDL_FRect srcWood{float(rb.woodSrcX), 0.0f,
                                    float(rb.srcSize), float(rb.srcSize)};
            const SDL_FRect dstWood{startX, row2Y + (rowH - iconSz) * 0.5f,
                                    iconSz, iconSz};
            SDL_RenderTexture(ren, hud.resTilesTex, &srcWood, &dstWood);
        }
        font.draw(ren, startX + iconSz + iconTextGap,
                  row2Y + (rowH - textH) * 0.5f, tScale, woodStr,
                  gUi.colors.wood);

        // Всплывающая подсказка при наведении на плашку ресурсов.
        float mx = 0.0f;
        float my = 0.0f;
        const bool mouseFocused = br::ui::getMouseRenderCoords(ren, mx, my);
        if (mouseFocused && mx >= box.x &&
            mx <= box.x + box.w && my >= box.y &&
            my <= box.y + box.h) {
            const std::string tip = "Золото: " + std::to_string(gold) +
                                    " / Лес: " + std::to_string(wood);
            br::ui::drawHudTooltip(
                ren, font, tip, box, ctx.viewW, ctx.viewH,
                SDL_Color{225, 185, 60, 255}, false, px0 - 4.0f);
        }
    } else {
        hud.resourcesBarRect = SDL_FRect{0.0f, 0.0f, 0.0f, 0.0f};
        font.draw(ren, px0 + float(panel.goldText[0]) * s,
                  py0 + float(panel.goldText[1]) * s, 1, std::to_string(gold),
                  gUi.colors.gold);
        font.draw(ren, px0 + float(panel.woodText[0]) * s,
                  py0 + float(panel.woodText[1]) * s, 1, std::to_string(wood),
                  gUi.colors.wood);
    }

    // Портрет в рамке и полосы здоровья/маны справа от него.
    const br::UnitState* pickedUnit = nullptr;
    for (int id : selection)
        for (const br::UnitState& u : sim.units)
            if (u.id == id) pickedUnit = &u;
    const SDL_FRect portBox{px0 + float(panel.portrait.x) * s,
                            py0 + float(panel.portrait.y) * s,
                            float(panel.portrait.w) * s,
                            float(panel.portrait.h) * s};
    if (pickedUnit) {
        const bool isBossTalabruk =
            (sim.bossPatched && pickedUnit->type == 15);
        const float side = SDL_min(portBox.w, portBox.h);
        const SDL_FRect dst{portBox.x + (portBox.w - side) * 0.5f,
                            portBox.y + (portBox.h - side) * 0.5f +
                                float(panel.portrait.spriteDy) * s,
                            side, side};
        if (isBossTalabruk && hud.btnSheet) {
            // hBUT = 74 -> 0-based индекс 73 в листе кнопок.
            const int bossIcon = 73;
            const int cell = gUi.panel.buttonSprite;
            const int cols = gUi.panel.buttonColumns;
            const SDL_FRect src{float((bossIcon % cols) * cell),
                                float((bossIcon / cols) * cell),
                                float(cell), float(cell)};
            SDL_RenderTexture(ren, hud.btnSheet, &src, &dst);
        } else {
            const SDL_FRect src = units.srcRect(pickedUnit->type, 0);
            SDL_RenderTexture(ren, units.texture(pickedUnit->owner), &src, &dst);
        }
        const br::UnitStats* st = rules.unit(pickedUnit->type);
        const float maxHp = (st && st->health > 0) ? float(st->health) : 1.0f;
        const float hpR = SDL_clamp(float(pickedUnit->hp) / maxHp, 0.0f, 1.0f);
        SDL_SetRenderDrawColor(ren, gUi.colors.health.r, gUi.colors.health.g,
                               gUi.colors.health.b, 255);
        const SDL_FRect hpBar{
            px0 + float(panel.healthBar.x) * s,
            py0 + float(panel.healthBar.y) * s +
                float(panel.healthBar.h) * s * (1.0f - hpR),
            float(panel.healthBar.w) * s, float(panel.healthBar.h) * s * hpR};
        SDL_RenderFillRect(ren, &hpBar);

        // Мана есть только у магов и части существ (units.json mana > 0);
        // шкала — от максимума MANA = 240, как в оригинале (wlie.asm).
        if (st && st->mana > 0) {
            const float maxMana =
                (contentRef && contentRef->spells.maxMana > 0)
                    ? float(contentRef->spells.maxMana)
                    : 240.0f;
            const float mR =
                SDL_clamp(float(pickedUnit->mana) / maxMana, 0.0f, 1.0f);
            SDL_SetRenderDrawColor(ren, gUi.colors.mana.r, gUi.colors.mana.g,
                                   gUi.colors.mana.b, 255);
            const SDL_FRect mnBar{
                px0 + float(panel.manaBar.x) * s,
                py0 + float(panel.manaBar.y) * s +
                    float(panel.manaBar.h) * s * (1.0f - mR),
                float(panel.manaBar.w) * s, float(panel.manaBar.h) * s * mR};
            SDL_RenderFillRect(ren, &mnBar);
        }

        // Уровень юнита больше не рисуется поверх портрета.
    }

    hud.commands = buildCommands(sim, *contentRef, selection, selectedBuilding,
                              side, fog, ctx);
    {
        static const char* kDefaultSlots[6] = {"R", "T", "Y", "U", "I", "O"};
        for (std::size_t i = 0; i < 6 && i < hud.commands.size(); ++i) {
            if (hud.commands[i].kind == CmdKind::None) continue;
            if (hud.commands[i].kind == CmdKind::Info) continue;
            if (hud.commands[i].kind == CmdKind::Shield) continue;
            const char* name = kDefaultSlots[i];
            if (keys && !keys->commandSlots[i].empty()) {
                const char* n = SDL_GetScancodeName(
                    static_cast<SDL_Scancode>(
                        keys->commandSlots[i].keys.front()));
                if (n && *n) name = n;
            }
            hud.commands[i].hotkeyLabel = name;
        }
    }
    const UiButtonGrid& grid = (selectedBuilding >= 0)
                                   ? panel.buildingButtons
                                   : panel.unitButtons;
    hud.commandRects = drawCommands(ren, font, units, *tileAtlasRef,
                                    hud.commands, grid, px0, py0, s, gold,
                                    wood, hud, ctx, keys);

    // 6 индикаторов outLED внизу правой панели WBAR.
    {
        static const char* kLedHints[6] = {
            "Тревога: атакованы ваши войска или здания",
            "Постройка здания завершена",
            "Здание разрушено или шахта истощена",
            "Боевой контакт",
            "Юнит обучен или исследование завершено",
            "Пожар: здание повреждено (< 75% HP), нужен ремонт"};
        constexpr SDL_Color kLedBrightOrange{255, 140, 0, 185};
        constexpr SDL_Color kLedBorderOrange{255, 175, 40, 235};

        float mx = 0.0f;
        float my = 0.0f;
        const bool mouseOverWindow = br::ui::getMouseRenderCoords(ren, mx, my);
        int hoveredLed = -1;

        const UiWbarLeds& wl = gUi.panel.wbarLeds;
        const int totalLeds = std::min(6, std::max(0, wl.cols * wl.rows));
        for (int idx = 0; idx < totalLeds; ++idx) {
            const SDL_FRect cell =
                wbarLedRect(idx, ctx.viewW, ctx.viewH);
            if (sim.led[idx] > 0 && ((sim.tick & 2) == 0)) {
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);
                SDL_SetRenderDrawColor(ren, kLedBrightOrange.r,
                                       kLedBrightOrange.g,
                                       kLedBrightOrange.b,
                                       kLedBrightOrange.a);
                SDL_RenderFillRect(ren, &cell);
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ren, kLedBorderOrange.r,
                                       kLedBorderOrange.g,
                                       kLedBorderOrange.b,
                                       kLedBorderOrange.a);
                SDL_RenderRect(ren, &cell);
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            }
            if (mouseOverWindow && mx >= cell.x && mx <= cell.x + cell.w &&
                my >= cell.y && my <= cell.y + cell.h)
                hoveredLed = idx;
        }

        if (hoveredLed >= 0) {
            const std::string tip = kLedHints[hoveredLed];
            const SDL_FRect cell =
                wbarLedRect(hoveredLed, ctx.viewW, ctx.viewH);
            br::ui::drawHudTooltip(ren, font, tip, cell, ctx.viewW,
                                   ctx.viewH,
                                   SDL_Color{255, 175, 40, 255}, true);
        }
    }

    drawHelpButton(ren, font, ctx.viewW, ctx.viewH);
}

SDL_FRect wbarLedRect(int idx, int viewW, int viewH) {
    const UiWbarLeds& wl = gUi.panel.wbarLeds;
    const PanelFrame pf = panelFrame(viewW, viewH);
    const int cols = (wl.cols > 0) ? wl.cols : 3;
    const int col = idx % cols;
    const int row = idx / cols;
    return SDL_FRect{
        pf.x + float(wl.x + col * (wl.cellW + wl.gapX)) * pf.scale,
        pf.y + float(wl.y + row * (wl.cellH + wl.gapY)) * pf.scale,
        float(wl.cellW) * pf.scale, float(wl.cellH) * pf.scale};
}

SDL_FRect resourcesBarRect(const HudState& hud) {
    return hud.resourcesBarRect;
}

SDL_FRect helpButtonRect(int viewW, int viewH) {
    const float size = 24.0f;
    return SDL_FRect{float(viewW) - size - 6.0f,
                     float(viewH) - size - 6.0f, size, size};
}

void drawHelpButton(SDL_Renderer* ren, br::FontAtlas& font,
                    int viewW, int viewH) {
    const SDL_FRect r = helpButtonRect(viewW, viewH);
    float mx = 0.0f;
    float my = 0.0f;
    SDL_MouseButtonFlags mb = 0;
    const bool focused = br::ui::getMouseRenderCoords(ren, mx, my, &mb);
    const bool hovered = focused &&
                         mx >= r.x && mx <= r.x + r.w &&
                         my >= r.y && my <= r.y + r.h;
    const bool pressed = hovered && ((mb & SDL_BUTTON_LMASK) != 0);

    SDL_SetRenderDrawColor(ren, pressed ? 130 : (hovered ? 95 : 52),
                           pressed ? 105 : (hovered ? 82 : 56),
                           pressed ? 30 : (hovered ? 30 : 76), 255);
    SDL_RenderFillRect(ren, &r);

    SDL_SetRenderDrawColor(ren, hovered ? 255 : 225,
                           hovered ? 245 : 185,
                           hovered ? 140 : 60, 255);
    SDL_RenderRect(ren, &r);
    if (hovered) {
        const SDL_FRect inner{r.x + 1.5f, r.y + 1.5f, r.w - 3.0f, r.h - 3.0f};
        SDL_RenderRect(ren, &inner);
    }

    const int scale = 2;
    const int tw = font.textWidth("?", scale);
    const int th = br::FontAtlas::textHeight(scale);
    const float shift = pressed ? 1.0f : 0.0f;
    font.draw(ren, r.x + (r.w - float(tw)) * 0.5f + shift,
              r.y + (r.h - float(th)) * 0.5f + shift, scale, "?",
              SDL_Color{255, 235, 115, 255});

    if (hovered) {
        const std::string tip = "Справка (F1)";
        br::ui::drawHudTooltip(ren, font, tip, r, viewW, viewH,
                               SDL_Color{255, 220, 60, 255}, true);
    }
}
