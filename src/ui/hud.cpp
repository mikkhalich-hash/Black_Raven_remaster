// ui/hud — интерфейс: реализация.
//
// Подробное описание — в ui/hud.h.
//
// Зависимости: game/selection.h, core (content, rules, sim, tech), render.
#include "ui/hud.h"

#include <algorithm>
#include <cstdio>

#include "core/tech.h"
#include "ui/ui_config.h"
#include "game/camera.h"
#include "game/selection.h"

// Текстуры панели и листа пиктограмм.
SDL_Texture* gPanelTex = nullptr;
SDL_Texture* gBtnSheet = nullptr;

// Кнопки текущего кадра и их прямоугольники.
std::vector<CmdButton> gCommands;
std::vector<SDL_FRect> gCommandRects;

namespace {

// Строка из unit_menu.json -> команда панели.
CmdKind commandKind(const std::string& kind) {
    if (kind == "move") return CmdKind::Move;
    if (kind == "harvest") return CmdKind::Harvest;
    if (kind == "repair") return CmdKind::Repair;
    if (kind == "build") return CmdKind::Build;
    if (kind == "research") return CmdKind::Research;
    if (kind == "hire") return CmdKind::Hire;
    if (kind == "build_menu") return CmdKind::BuildMenu;
    if (kind == "harvest_menu") return CmdKind::HarvestMenu;
    if (kind == "back") return CmdKind::Back;
    if (kind == "cancel") return CmdKind::Cancel;
    if (kind == "attack") return CmdKind::Attack;
    if (kind == "stop") return CmdKind::Stop;
    if (kind == "shield") return CmdKind::Shield;
    if (kind == "spell") return CmdKind::Spell;
    if (kind == "info") return CmdKind::Info;
    if (kind == "page") return CmdKind::Page;
    if (kind == "path") return CmdKind::Path;
    if (kind == "wall") return CmdKind::Wall;
    return CmdKind::None;
}

}  // namespace

// Грузит панель (panel.png, вырезан из WBAR) и лист пиктограмм (WHUMBUTT).
//
// Вход: ren. Выход: true, если панель загружена.
bool loadHudTextures(SDL_Renderer* ren) {
    bool panelOk = false;
    if (SDL_Surface* panelSurf = SDL_LoadPNG(gUi.panel.sprite.c_str())) {
        gPanelTex = SDL_CreateTextureFromSurface(ren, panelSurf);
        SDL_DestroySurface(panelSurf);
        if (gPanelTex) SDL_SetTextureScaleMode(gPanelTex, SDL_SCALEMODE_NEAREST);
        panelOk = gPanelTex != nullptr;
        std::printf("панель: %s\n", panelOk ? "загружена из WBAR" : SDL_GetError());
    } else {
        std::printf("панель: %s\n", SDL_GetError());
    }

    if (SDL_Surface* bs = SDL_LoadPNG(gUi.panel.buttonsSheet.c_str())) {
        gBtnSheet = SDL_CreateTextureFromSurface(ren, bs);
        SDL_DestroySurface(bs);
        if (gBtnSheet) SDL_SetTextureScaleMode(gBtnSheet, SDL_SCALEMODE_NEAREST);
        std::printf("кнопки: лист пиктограмм %s\n",
                    gBtnSheet ? "загружен" : "не загружен");
    }
    return panelOk;
}

void destroyHudTextures() {
    if (gPanelTex) SDL_DestroyTexture(gPanelTex);
    if (gBtnSheet) SDL_DestroyTexture(gBtnSheet);
    gPanelTex = nullptr;
    gBtnSheet = nullptr;
}

// Рисует подсказку и сведения о выделенном юните.
//
// Логика: вверху слева — строка управления, ниже — тип, здоровье и действие
// выделенного юнита. Если ничего не выделено, показывается только подсказка.
//
// Вход: ren; font — шрифт игры; sim — состояние; selectedId; catalog, rules.
void drawHud(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
             const std::vector<int>& selection, const br::UnitCatalog& catalog,
             const br::Rules& rules, int groupIndex, int playerSide) {
    // Сначала собираем строки, потом рисуем подложку: карта бывает и
    // светлой, и цветной, поэтому текст кладём на полупрозрачное тёмное
    // поле — иначе белые буквы пропадают на белой бумаге тайлов.
    const std::string hint =
        "ЛКМ — выбрать, ПКМ — приказ, H — лес, G — шахта, Ctrl+цифра — группа";

    const int selectedId = selection.empty() ? -1 : selection.front();
    const br::UnitState* u = nullptr;
    for (const br::UnitState& x : sim.units)
        if (x.id == selectedId) u = &x;

    std::string info;
    if (!u) {
        info = "никто не выбран";
    } else {
        std::string name = "юнит " + std::to_string(u->id);
        if (const br::UnitSprite* sp = catalog.byId(u->type))
            name = sp->name + " (" + std::to_string(u->id) + ")";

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

        info = name + ", здоровье " + std::to_string(u->hp) + ", " + action;
        if (selection.size() > 1)
            info += ", выделено " + std::to_string(selection.size());
        if (groupIndex >= 0)
            info += ", группа " + std::to_string(groupIndex + 1);
    }

    // Ресурсы стороны: деньги и лес, как на панели оригинала.
    std::string res;
    if (playerSide >= 0 && playerSide < int(sim.pools.size())) {
        const br::ResourcePool& pool = sim.pools[std::size_t(playerSide)];
        res = "деньги " + br::ResourcePool::format(pool.amount(playerSide, pool.kindOfRole("money")), pool.digits()) +
              "   лес " + br::ResourcePool::format(pool.amount(playerSide, pool.kindOfRole("wood")), pool.digits());
    }

    const int wHint = font.textWidth(hint, 1);
    const int wInfo = font.textWidth(info, 1);
    const int wRes = font.textWidth(res, 1);
    int width = wHint > wInfo ? wHint : wInfo;
    if (wRes > width) width = wRes;
    width += 12;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 150);
    const SDL_FRect panel{4.0f, 6.0f, float(width), 50.0f};
    SDL_RenderFillRect(ren, &panel);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    font.draw(ren, 8.0f, 10.0f, 1, hint, SDL_Color{255, 255, 255, 255});
    font.draw(ren, 8.0f, 26.0f, 1, res, SDL_Color{140, 220, 255, 255});
    if (!u) {
        font.draw(ren, 8.0f, 42.0f, 1, info, SDL_Color{170, 170, 170, 255});
        return;
    }
    font.draw(ren, 8.0f, 42.0f, 1, info, SDL_Color{255, 255, 96, 255});

    (void)rules;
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

// Кнопки для текущего выделения.
//
// Вход: sim; content; selection; selectedBuilding.
// Выход: до 12 кнопок в порядке показа.
namespace {

// Базовый значок ветки исследований (номера из ui_buttons.json).
int branchIcon(const std::string& id) {
    if (id == "archer") return gUi.buttons.bow;
    if (id == "blade") return gUi.buttons.blade;
    if (id == "shield") return gUi.buttons.shield;
    if (id == "horse") return gUi.buttons.horse;
    if (id == "cleric_spells") return gUi.buttons.spellCleric;
    if (id == "wizard_spells") return gUi.buttons.spellWizard;
    return -1;
}

}  // namespace

std::vector<CmdButton> buildCommands(const br::SimState& sim,
                                     const br::Content& content,
                                     const std::vector<int>& selection,
                                     int selectedBuilding, int side) {
    std::vector<CmdButton> out;

    auto addAction = [&](const br::MenuAction& a) {
        CmdButton b;
        b.kind = commandKind(a.kind);
        b.name = a.name;
        b.icon = a.icon;
        b.arg = a.arg;

        int branch = -1;
        int branchLevel = 0;
        if (!a.branch.empty()) {
            branch = br::researchIndex(content.tech, a.branch);
            if (branch >= 0) branchLevel = br::researchLevel(sim, side, branch);
        }
        if (a.iconBase >= 0 && branch >= 0)
            b.icon = a.iconBase + branchLevel;
        bool reqOk = true;
        if (!a.requiredBuilding.empty()) {
            reqOk = false;
            for (const br::BuildingState& bs : sim.buildings) {
                if (!bs.alive || bs.owner != side) continue;
                const br::BuildingInfo* info = content.rules.building(bs.type);
                if (info && info->key == a.requiredBuilding) { reqOk = true; break; }
            }
        }
        // Если нужно здание, а его нет — кнопки в меню нет (как в оригинале).
        if (!reqOk) return;
        const bool techOk =
            a.minLevel <= 0 || (branch >= 0 && branchLevel >= a.minLevel);
        b.enabled = techOk;

        if (a.kind.empty()) {
            b.enabled = false;   // пустой слот
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::None) return;

        if (b.kind == CmdKind::Spell) {
            const br::SpellDef* sd = content.spells.find(a.arg);
            if (!sd) {
                b.enabled = false;
                out.push_back(b);
                return;
            }
            if (b.name.empty()) b.name = sd->name;
            bool hasMana = false;
            for (int id : selection) {
                for (const br::UnitState& x : sim.units)
                    if (x.id == id && x.alive && x.mana >= sd->minMana)
                        hasMana = true;
            }
            b.enabled = techOk && hasMana;
            out.push_back(b);
            return;
        }

        if (b.kind == CmdKind::Build) {
            for (const br::BuildingInfo& bi : content.rules.buildings) {
                if (bi.key != a.key) continue;

                // hmaxB1/hmaxB2 задают, сколько стандартных/продвинутых
                // зданий доступно в меню стройки.
                if (content.limits.valid && (side == 0 || side == 1)) {
                    const br::SideLimits& lim = content.limits.sides[side];
                    int b1Rank = 0;
                    if (bi.key == "hut" || bi.key == "shack") b1Rank = 1;
                    else if (bi.key == "sawmill" ||
                             bi.key == "lumber_mill")
                        b1Rank = 2;

                    int b2Rank = 0;
                    if (bi.key == "church" || bi.key == "temple") b2Rank = 1;
                    else if (bi.key == "smith" || bi.key == "forge")
                        b2Rank = 2;
                    else if (bi.key == "stable" || bi.key == "kennel")
                        b2Rank = 3;
                    else if (bi.key == "tower" || bi.key == "watchtower")
                        b2Rank = 4;

                    if (b1Rank > 0 && lim.maxB1 < b1Rank) return;
                    if (b2Rank > 0 && lim.maxB2 < b2Rank) return;
                }

                b.arg = bi.id;
                b.tile = bi.tile;
                b.money = bi.costMoney;
                b.wood = bi.costWood;
                if (b.icon < 0) b.icon = bi.icon;
                if (b.name.empty()) b.name = bi.name;
                out.push_back(b);
                return;
            }
            b.enabled = false;
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Hire) {
            const br::UnitStats* st = content.rules.unit(a.arg);
            if (!st) {
                b.enabled = false;
                out.push_back(b);
                return;
            }
            b.unitType = a.arg;
            b.owner = side;
            b.money = st->hireCost;
            b.wood = st->hireWood;
            if (b.name.empty()) b.name = st->name;
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Research) {
            const int branch = br::researchIndex(content.tech, a.key);
            if (branch < 0) {
                b.enabled = false;
                out.push_back(b);
                return;
            }
            const int current = br::researchLevel(sim, side, branch);
            const int target = a.level > 0 ? a.level : current + 1;
            const br::TechStep step =
                br::techLevelFor(content.tech, a.key, target);
            b.arg = branch;
            b.researchLevel = target;
            b.money = step.cost;
            b.enabled = techOk && step.time > 0 && target == current + 1;
            if (b.name.empty()) {
                if (const br::Research* r = br::findResearch(content.tech, a.key))
                    b.name = r->name;
            }
            if (b.icon < 0) b.icon = branchIcon(a.key) + target;
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Page) {
            b.page = a.arg;
            if (b.name.empty()) b.name = "Ещё";
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Info) {
            b.infoKind = (a.key == "people") ? 1 : 0;
            out.push_back(b);
            return;
        }
        out.push_back(b);
    };

    auto addBuildingFallback = [&](const br::BuildingInfo& bi,
                                   const br::BuildingState& bstate) {
        auto hasBuilding = [&](const char* key) {
            for (const br::BuildingState& x : sim.buildings) {
                if (!x.alive || x.owner != side) continue;
                const br::BuildingInfo* info = content.rules.building(x.type);
                if (info && info->key == key) return true;
            }
            return false;
        };
        if (bi.menu == br::BuildingMenu::Hire) {
            for (std::size_t pi = 0; pi < bi.produces.size(); ++pi) {
                const int t = bi.produces[pi];
                const br::UnitSprite* sp = content.catalog.byId(t);
                const std::string role = sp ? sp->role : std::string();
                // Недоступная кнопка остаётся пустым слотом, а не сдвигает
                // соседние влево (спецификация §9.5).
                if (role == "archer" && !hasBuilding("sawmill")) {
                    out.push_back(CmdButton{});
                    continue;
                }
                if (role == "cavalry" && !hasBuilding("stable")) {
                    out.push_back(CmdButton{});
                    continue;
                }
                if (role == "siege" && !hasBuilding("smith")) {
                    out.push_back(CmdButton{});
                    continue;
                }
                CmdButton b;
                b.kind = CmdKind::Hire;
                b.arg = t;
                b.unitType = t;
                b.owner = bstate.owner;
                out.push_back(b);
            }
            for (std::size_t i = 0;
                 i < bi.menuIcons.size() && i < out.size(); ++i)
                if (bi.menuIcons[i] >= 0) out[i].icon = bi.menuIcons[i];
        } else if (bi.menu == br::BuildingMenu::Research) {
            for (const std::string& branch : bi.researchBranches) {
                br::MenuAction a;
                a.kind = "research";
                a.key = branch;
                addAction(a);
            }
        }
        if (bi.menuCancel) {
            CmdButton b;
            b.kind = CmdKind::Cancel;
            b.name = "Отмена";
            b.icon = gUi.buttons.cancel;
            out.push_back(b);
        }
    };

    if (selectedBuilding >= 0) {
        const br::BuildingState* bstate = nullptr;
        for (const br::BuildingState& x : sim.buildings)
            if (x.id == selectedBuilding) bstate = &x;
        if (!bstate) return out;
        const br::BuildingInfo* bi = content.rules.building(bstate->type);
        if (!bi) return out;

        // Занятое здание (строится или производит): по спецификации панель
        // оставляет только «Отмену» в шестом слоте, остальные пустые.
        if (bstate->buildProgress > 0 || bstate->produceType >= 0) {
            out.assign(5, CmdButton{});
            CmdButton cancel;
            cancel.kind = CmdKind::Cancel;
            cancel.name = "Отмена";
            cancel.icon = gUi.buttons.cancel;
            out.push_back(cancel);
            return out;
        }

        const auto it = content.buildingMenus.byKey.find(bi->key);
        if (it != content.buildingMenus.byKey.end()) {
            for (const br::MenuAction& a : it->second) addAction(a);
        } else {
            addBuildingFallback(*bi, *bstate);
        }
        // Счётчик очереди на кнопках найма: текущий + ожидающие этого типа.
        for (CmdButton& cb : out) {
            if (cb.kind != CmdKind::Hire) continue;
            int queued = (bstate->produceType == cb.arg) ? 1 : 0;
            for (int t : bstate->queue)
                if (t == cb.arg) ++queued;
            cb.queued = queued;
        }
        return out;
    }

    const br::UnitState* first = nullptr;
    for (int id : selection) {
        for (const br::UnitState& x : sim.units)
            if (x.id == id && x.alive) { first = &x; break; }
        if (first) break;
    }
    if (!first) return out;

    const auto it = content.unitMenu.byType.find(first->type);
    if (it == content.unitMenu.byType.end()) return out;

    const std::vector<br::MenuAction>* actions = &it->second.main;
    if (gApp.cmdPage != 0) {
        const auto page = it->second.pages.find(gApp.cmdPage);
        if (page != it->second.pages.end()) actions = &page->second;
    }
    for (const br::MenuAction& a : *actions) addAction(a);
    return out;
}

// Рисует панель команд внизу справа и возвращает прямоугольники кнопок.
//
// Логика (как в оригинале): кнопки идут сеткой 3 в ряд и 2 ряда, каждая с
// рамкой; иконка внутри — тайл здания или кадр спрайта юнита, под ней цена.
std::vector<SDL_FRect> drawCommands(SDL_Renderer* ren, br::FontAtlas& font,
                                    br::UnitAtlas& units, br::TileAtlas& atlas,
                                    const std::vector<CmdButton>& buttons,
                                    const UiButtonGrid& grid, float px0,
                                    float s) {
    std::vector<SDL_FRect> rects;
    // Клетки сетки в координатах спрайта панели — из ui.json (unit_buttons
    // или building_buttons).
    const std::array<int, 2>& cellX = grid.x;
    const std::array<int, 3>& cellY = grid.y;
    const float cellSize = float(grid.size);

    for (std::size_t i = 0; i < buttons.size() && i < 6; ++i) {
        const int col = int(i) % 2;
        const int row = int(i) / 2;
        const SDL_FRect r{px0 + float(cellX[col]) * s, float(cellY[row]) * s,
                          cellSize * s, cellSize * s};
        rects.push_back(r);

        SDL_SetRenderDrawColor(ren, buttons[i].enabled ? 70 : 35,
                               buttons[i].enabled ? 60 : 30,
                               buttons[i].enabled ? 20 : 25, 255);
        SDL_RenderFillRect(ren, &r);

        // Иконка растягивается на всё посадочное место (кнопка = ячейка).
        const SDL_FRect icon = r;
        if (gBtnSheet && buttons[i].icon >= 0) {
            // Пиктограмма из листа: индекс = row * columns + col.
            const int cell = gUi.panel.buttonSprite;
            const int cols = gUi.panel.buttonColumns;
            const SDL_FRect src{float((buttons[i].icon % cols) * cell),
                                float((buttons[i].icon / cols) * cell),
                                float(cell), float(cell)};
            SDL_RenderTexture(ren, gBtnSheet, &src, &icon);
        } else if (buttons[i].tile > 0) {
            const SDL_FRect src = atlas.srcRect(buttons[i].tile);
            SDL_RenderTexture(ren, atlas.texture(), &src, &icon);
        } else if (buttons[i].unitType >= 0) {
            const SDL_FRect src = units.srcRect(buttons[i].unitType, 0);
            SDL_RenderTexture(ren, units.texture(buttons[i].owner), &src, &icon);
        } else {
            // Без иконки (команды вроде «Идти») — пишем название в кнопке.
            font.draw(ren, r.x + 2.0f, r.y + 4.0f, 1, buttons[i].name,
                      SDL_Color{255, 255, 255, 255});
        }

        std::string price;
        if (buttons[i].money > 0) price = std::to_string(buttons[i].money);
        if (buttons[i].wood > 0)
            price += (price.empty() ? "" : "+") + std::to_string(buttons[i].wood);
        if (!price.empty()) {
            // Счётчик очереди занимает левый нижний угол — цену сдвигаем.
            const float priceX =
                buttons[i].queued > 0
                    ? r.x + r.w - float(font.textWidth(price, 1)) - 1.0f
                    : r.x + 1.0f;
            font.draw(ren, priceX, r.y + r.h - 11.0f, 1, price,
                      SDL_Color{220, 220, 120, 255});
        }

        // Счётчик заказанных юнитов: контрастная цифра в левом нижнем углу
        // кнопки (только если заказов больше нуля).
        if (buttons[i].queued > 0) {
            const std::string count = std::to_string(buttons[i].queued);
            const int tw = font.textWidth(count, 1);
            const SDL_FRect badge{r.x + 1.0f, r.y + r.h - 11.0f,
                                  float(tw + 4), 10.0f};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 215);
            SDL_RenderFillRect(ren, &badge);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            font.draw(ren, r.x + 3.0f, r.y + r.h - 10.0f, 1, count,
                      SDL_Color{255, 240, 120, 255});
        }

        SDL_SetRenderDrawColor(ren, buttons[i].enabled ? 255 : 120,
                               buttons[i].enabled ? 220 : 110,
                               buttons[i].enabled ? 60 : 60, 255);
        SDL_RenderRect(ren, &r);
    }
    return rects;
}

// Нижняя панель: отряд слева, сведения о здании справа.
//
// Логика:
//   1. Тёмная полоса на всю ширину, высотой 64 px.
//   2. Слева — до 8 иконок выделенных: кадр спрайта, полоска здоровья,
//      номер группы.
//   3. Справа — имя и прочность выбранного здания, очередь производства.
//
// Вход: ren; font — шрифт; sim; selection; catalog; rules; units — атлас
//   спрайтов (для иконок); selectedBuilding — id здания или -1.
void drawUi(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
            const std::vector<int>& selection, const br::UnitCatalog& catalog,
            const br::Rules& rules, br::UnitAtlas& units, int selectedBuilding,
            const br::Content* contentRef, br::TileAtlas* tileAtlasRef,
            int playerSide) {
    const UiBottom& bottom = gUi.bottom;
    const float panelY = float(kHeight - bottom.height);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 185);
    const SDL_FRect bar{0.0f, panelY, float(kWidth), float(bottom.height)};
    SDL_RenderFillRect(ren, &bar);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    // Отряд.
    int shown = 0;
    for (int id : selection) {
        if (shown >= 8) break;
        const br::UnitState* u = nullptr;
        for (const br::UnitState& x : sim.units)
            if (x.id == id) u = &x;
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

        const int g = groupOfUnit(u->id);
        if (g >= 0)
            font.draw(ren, x0 + 19.0f, panelY + 18.0f, 1, std::to_string(g + 1),
                      SDL_Color{255, 230, 60, 255});
        ++shown;
    }
    if (shown == 0)
        font.draw(ren, float(bottom.textX), panelY + 24.0f, 1, "отряд не выбран",
                  SDL_Color{150, 150, 150, 255});
    else
        font.draw(ren, float(bottom.textX), panelY + 44.0f, 1,
                  "выбрано " + std::to_string(selection.size()),
                  SDL_Color{150, 150, 150, 255});

    // Здание.
    const float bx0 = float(kWidth) * bottom.buildingX;
    if (selectedBuilding >= 0) {
        const br::BuildingState* b = nullptr;
        for (const br::BuildingState& x : sim.buildings)
            if (x.id == selectedBuilding) b = &x;
        if (b) {
            const br::BuildingInfo* bi = rules.building(b->type);
            const std::string name = bi ? bi->name : ("здание " + std::to_string(b->type));
            font.draw(ren, bx0, panelY + 6.0f, 1, name, SDL_Color{255, 255, 255, 255});
            font.draw(ren, bx0, panelY + 22.0f, 1,
                      "прочность " + std::to_string(b->hp) +
                          (bi ? " из " + std::to_string(bi->health) : ""),
                      SDL_Color{200, 200, 120, 255});
            std::string state;
            if (b->buildProgress > 0)
                state = "строится, осталось " + std::to_string(b->buildProgress);
            else if (b->produceType >= 0) {
                const br::UnitStats* ust = rules.unit(b->produceType);
                state = "готовится " + (ust ? ust->name : std::string("юнит")) +
                        ", осталось " + std::to_string(b->produceTicksLeft);
            } else {
                state = "готово, очередь пуста";
            }
            font.draw(ren, bx0, panelY + 38.0f, 1, state,
                      SDL_Color{150, 200, 255, 255});
            font.draw(ren, bx0, panelY + 52.0f, 1,
                      "1 — крестьянин, 2 — лучник, 3 — мечник",
                      SDL_Color{140, 140, 140, 255});
        } else {
            font.draw(ren, bx0, panelY + 24.0f, 1, "здание не найдено",
                      SDL_Color{150, 150, 150, 255});
        }
    } else {
        font.draw(ren, bx0, panelY + 24.0f, 1, "здание не выбрано",
                  SDL_Color{120, 120, 120, 255});
    }

    // Правая колонка: спрайт панели, поверх — динамика. Геометрия и цвета
    // из ui.json (gUi), чтобы панель можно было менять без сборки.
    const UiPanel& panel = gUi.panel;
    const float s = float(kHeight) / float(panel.spriteHeight);
    const float panelW2 = float(panel.spriteWidth) * s;
    const float px0 = float(kWidth) - panelW2;
    if (gPanelTex) {
        const SDL_FRect dst{px0, 0.0f, panelW2, float(kHeight)};
        SDL_RenderTexture(ren, gPanelTex, nullptr, &dst);
    } else {
        SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
        const SDL_FRect dst{px0, 0.0f, panelW2, float(kHeight)};
        SDL_RenderFillRect(ren, &dst);
    }

    // Числа ресурсов внутри рамок спрайта.
    const int side = playerSide;
    const int gold = sim.pools.empty() ? 0 : sim.pools[std::size_t(side)].amount(side, sim.pools[std::size_t(side)].kindOfRole("money"));
    const int wood = sim.pools.empty() ? 0 : sim.pools[std::size_t(side)].amount(side, sim.pools[std::size_t(side)].kindOfRole("wood"));
    font.draw(ren, px0 + float(panel.goldText[0]) * s,
              float(panel.goldText[1]) * s, 1, std::to_string(gold), gUi.colors.gold);
    font.draw(ren, px0 + float(panel.woodText[0]) * s,
              float(panel.woodText[1]) * s, 1, std::to_string(wood), gUi.colors.wood);

    // Портрет в рамке и полосы здоровья/маны справа от него.
    const br::UnitState* pickedUnit = nullptr;
    for (int id : selection)
        for (const br::UnitState& u : sim.units)
            if (u.id == id) pickedUnit = &u;
    const SDL_FRect portBox{px0 + float(panel.portrait.x) * s,
                            float(panel.portrait.y) * s,
                            float(panel.portrait.w) * s,
                            float(panel.portrait.h) * s};
    if (pickedUnit) {
        // Спрайт 16x16 вписываем в рамку квадратом по центру, без искажения.
        const SDL_FRect src = units.srcRect(pickedUnit->type, 0);
        const float side = SDL_min(portBox.w, portBox.h);
        const SDL_FRect dst{portBox.x + (portBox.w - side) * 0.5f,
                            portBox.y + (portBox.h - side) * 0.5f +
                                float(panel.portrait.spriteDy) * s,
                            side, side};
        SDL_RenderTexture(ren, units.texture(pickedUnit->owner), &src, &dst);
        const br::UnitStats* st = rules.unit(pickedUnit->type);
        const float maxHp = (st && st->health > 0) ? float(st->health) : 1.0f;
        const float hpR = SDL_clamp(float(pickedUnit->hp) / maxHp, 0.0f, 1.0f);
        SDL_SetRenderDrawColor(ren, gUi.colors.health.r, gUi.colors.health.g,
                               gUi.colors.health.b, 255);
        const SDL_FRect hpBar{
            px0 + float(panel.healthBar.x) * s,
            float(panel.healthBar.y) * s +
                float(panel.healthBar.h) * s * (1.0f - hpR),
            float(panel.healthBar.w) * s, float(panel.healthBar.h) * s * hpR};
        SDL_RenderFillRect(ren, &hpBar);

        // Мана есть только у магов и части существ (units.json mana > 0);
        // шкала — от максимума MANA = 240, как в оригинале (wlie.asm).
        if (st && st->mana > 0) {
            const float mR =
                SDL_clamp(float(pickedUnit->mana) / 240.0f, 0.0f, 1.0f);
            SDL_SetRenderDrawColor(ren, gUi.colors.mana.r, gUi.colors.mana.g,
                                   gUi.colors.mana.b, 255);
            const SDL_FRect mnBar{
                px0 + float(panel.manaBar.x) * s,
                float(panel.manaBar.y) * s +
                    float(panel.manaBar.h) * s * (1.0f - mR),
                float(panel.manaBar.w) * s, float(panel.manaBar.h) * s * mR};
            SDL_RenderFillRect(ren, &mnBar);
        }

        const br::UnitStats* pst = rules.unit(pickedUnit->type);
        font.draw(ren, px0 + float(panel.nameText[0]) * s, float(panel.nameText[1]) * s, 1,
                  pst ? pst->name : "",
                  SDL_Color{230, 230, 230, 255});

        // Уровень юнита: значок ветки по роли плюс изученный уровень
        // (в оригинале — base + researchLevel, см. docs/UI_BUTTONS.md).
        const br::UnitSprite* psp = catalog.byId(pickedUnit->type);
        int baseIcon = -1;
        int branchIdx = -1;
        if (psp) {
            if (psp->role == "archer") {
                baseIcon = gUi.buttons.bow;
                branchIdx = br::researchIndex(contentRef->tech, "archer");
            } else if (psp->role == "warrior") {
                baseIcon = gUi.buttons.blade;
                branchIdx = br::researchIndex(contentRef->tech, "blade");
            } else if (psp->role == "cavalry") {
                baseIcon = gUi.buttons.horse;
                branchIdx = br::researchIndex(contentRef->tech, "horse");
            } else if (psp->role == "priest") {
                baseIcon = gUi.buttons.spellCleric;
                branchIdx = br::researchIndex(contentRef->tech, "cleric_spells");
            } else if (psp->role == "wizard") {
                baseIcon = gUi.buttons.spellWizard;
                branchIdx = br::researchIndex(contentRef->tech, "wizard_spells");
            }
        }
        const int shieldIdx = br::researchIndex(contentRef->tech, "shield");
        const UiLevelIcons& li = panel.levelIcons;
        int slot = 0;
        auto drawLevel = [&](int base, int idx) {
            if (base < 0 || idx < 0 || !gBtnSheet) return;
            const int icon = base + br::researchLevel(sim, playerSide, idx);
            const int cell = gUi.panel.buttonSprite;
            const int cols = gUi.panel.buttonColumns;
            const SDL_FRect src{float((icon % cols) * cell),
                                float((icon / cols) * cell), float(cell),
                                float(cell)};
            const SDL_FRect dst{
                px0 + float(li.x + slot * (li.size + li.gap)) * s,
                float(li.y) * s, float(li.size) * s, float(li.size) * s};
            SDL_RenderTexture(ren, gBtnSheet, &src, &dst);
            ++slot;
        };
        drawLevel(baseIcon, branchIdx);
        if (psp && (psp->role == "archer" || psp->role == "warrior" ||
                    psp->role == "cavalry"))
            drawLevel(gUi.buttons.shield, shieldIdx);
    }

    gCommands = buildCommands(sim, *contentRef, selection, selectedBuilding, side);
    const UiButtonGrid& grid = (selectedBuilding >= 0)
                                   ? panel.buildingButtons
                                   : panel.unitButtons;
    gCommandRects = drawCommands(ren, font, units, *tileAtlasRef, gCommands,
                                 grid, px0, s);
}

void drawMissionBanner(SDL_Renderer* ren, br::FontAtlas& font,
                       br::MissionOutcome outcome) {
    if (outcome == br::MissionOutcome::None) return;
    const char* text = outcome == br::MissionOutcome::Win
                           ? "МИССИЯ ВЫПОЛНЕНА"
                           : "МИССИЯ ПРОВАЛЕНА";
    const int w = font.textWidth(text, 3);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 180);
    const SDL_FRect band{float(kWidth / 2 - w / 2 - 16), float(kHeight / 2 - 28),
                         float(w + 32), 56.0f};
    SDL_RenderFillRect(ren, &band);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    font.draw(ren, float(kWidth / 2 - w / 2), float(kHeight / 2 - 12), 3, text,
              outcome == br::MissionOutcome::Win ? SDL_Color{120, 255, 120, 255}
                                                : SDL_Color{255, 120, 120, 255});
}

void drawSelectionBox(SDL_Renderer* ren) {
    if (!gApp.boxActive || !gApp.boxDragging) return;
    const SDL_FRect box{SDL_min(gApp.boxX0, gApp.boxX1),
                        SDL_min(gApp.boxY0, gApp.boxY1),
                        SDL_max(gApp.boxX0, gApp.boxX1) - SDL_min(gApp.boxX0, gApp.boxX1),
                        SDL_max(gApp.boxY0, gApp.boxY1) - SDL_min(gApp.boxY0, gApp.boxY1)};
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 255, 255, 255, 40);
    SDL_RenderFillRect(ren, &box);
    SDL_SetRenderDrawColor(ren, 255, 230, 60, 255);
    SDL_RenderRect(ren, &box);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

void drawBriefing(SDL_Renderer* ren, br::FontAtlas& font,
                  const std::vector<std::string>& lines,
                  const std::string& title) {
    // Затемнение всего экрана и панель по центру.
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 200);
    const SDL_FRect full{0.0f, 0.0f, float(kWidth), float(kHeight)};
    SDL_RenderFillRect(ren, &full);

    const float pw = float(kWidth) * 0.6f;
    const float ph = 60.0f + float(lines.size()) * 14.0f;
    const SDL_FRect panel{float(kWidth) * 0.2f,
                          (float(kHeight) - ph) / 2.0f, pw, ph};
    SDL_SetRenderDrawColor(ren, 30, 30, 40, 240);
    SDL_RenderFillRect(ren, &panel);
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &panel);

    font.draw(ren, panel.x + 12.0f, panel.y + 10.0f, 1, title,
              SDL_Color{255, 230, 60, 255});
    float y = panel.y + 30.0f;
    for (const std::string& l : lines) {
        font.draw(ren, panel.x + 12.0f, y, 1, l, SDL_Color{230, 230, 230, 255});
        y += 14.0f;
    }
    font.draw(ren, panel.x + 12.0f, panel.y + ph - 18.0f, 1,
              "любая клавиша — начать", SDL_Color{150, 150, 150, 255});
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}




