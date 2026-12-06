// ui/hud — интерфейс: реализация.
//
// Подробное описание — в ui/hud.h.
//
// Зависимости: game/selection.h, core (content, rules, sim, tech), render.
#include "ui/hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/tech.h"
#include "ui/ui_config.h"
#include "ui/hud_minimap.h"
#include "game/camera.h"
#include "game/selection.h"

// Текстуры панели и листа пиктограмм.
SDL_Texture* gPanelTex = nullptr;
SDL_Texture* gBtnSheet = nullptr;
SDL_Texture* gResTilesTex = nullptr;
SDL_Texture* gBriefingScreenTex = nullptr;
std::string gBriefingScreenPath;

// Кнопки текущего кадра и их прямоугольники.
std::vector<CmdButton> gCommands;
std::vector<SDL_FRect> gCommandRects;
SDL_FRect gResourcesBarRect{0.0f, 0.0f, 0.0f, 0.0f};

PanelFrame panelFrame() {
    const UiPanel& panel = gUi.panel;
    // Постоянный масштаб панели при любом разрешении: растёт только обзор
    // карты. Логический пиксель уже имеет постоянный физический размер
    // (kWidth/kHeight поделены на dpi * uiScale), поэтому панель не должна
    // тянуться за высотой окна.
    const float s = (kHeight >= 600) ? 3.0f : 2.0f;
    PanelFrame pf;
    pf.scale = s;
    pf.w = float(panel.spriteWidth) * s;
    pf.h = float(panel.spriteHeight) * s;
    pf.x = float(kWidth) - pf.w;
    const float freeY = std::max(0.0f, float(kHeight) - pf.h);
    pf.y = freeY * 0.62f;
    return pf;
}

SDL_FRect gameViewportRect() {
    const float w = std::max(64.0f, panelFrame().x);
    const float h = std::max(64.0f, float(kHeight - gUi.bottom.height));
    return SDL_FRect{0.0f, 0.0f, w, h};
}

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
    if (kind == "hold") return CmdKind::Hold;
    if (kind == "spell") return CmdKind::Spell;
    if (kind == "info") return CmdKind::Info;
    if (kind == "page") return CmdKind::Page;
    if (kind == "path") return CmdKind::Path;
    if (kind == "wall") return CmdKind::Wall;
    if (kind == "deliver") return CmdKind::Deliver;
    if (kind == "drop_cargo") return CmdKind::DropCargo;
    return CmdKind::None;
}

// Запасное название кнопки, если в JSON не задано поле name.
std::string defaultCommandLabel(const CmdButton& b) {
    switch (b.kind) {
        case CmdKind::Move: return "Идти";
        case CmdKind::Attack: return "Атака";
        case CmdKind::Stop: return "Стой";
        case CmdKind::Repair: return "Ремонт";
        case CmdKind::Harvest:
            return b.arg != 0 ? "Добывать золото" : "Рубить лес";
        case CmdKind::BuildMenu: return "Постройки";
        case CmdKind::HarvestMenu: return "Добыча";
        case CmdKind::Page: return "Ещё";
        case CmdKind::Back: return "Назад";
        case CmdKind::Cancel: return "Отмена";
        case CmdKind::Path: return "Дорога";
        case CmdKind::Wall: return "Частокол";
        case CmdKind::Shield: return "Защита";
        case CmdKind::Hold: return "Держать";
        case CmdKind::Deliver: return "Нести на склад";
        case CmdKind::DropCargo: return "Бросить груз";
        case CmdKind::Info:
            return b.infoKind == 1 ? "Население" : "Пища";
        default: return {};
    }
}

// Собирает первую строку подсказки: название и причину блокировки.
// Цена со значками ресурсов рисуется отдельной второй строкой.
std::string commandTooltip(const CmdButton& b) {
    std::string title = b.name.empty() ? defaultCommandLabel(b) : b.name;
    if (title.empty()) return {};
    if (b.kind == CmdKind::Move)
        title += " (Shift+ПКМ — включить режим)";

    if (!b.enabled && !b.disabledReason.empty())
        return title + " (" + b.disabledReason + ")";
    return title;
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

    if (!gUi.panel.resourcesBar.sprite.empty()) {
        if (SDL_Surface* rs =
                SDL_LoadPNG(gUi.panel.resourcesBar.sprite.c_str())) {
            gResTilesTex = SDL_CreateTextureFromSurface(ren, rs);
            SDL_DestroySurface(rs);
            if (gResTilesTex)
                SDL_SetTextureScaleMode(gResTilesTex, SDL_SCALEMODE_NEAREST);
        }
    }
    return panelOk;
}

void destroyHudTextures() {
    if (gPanelTex) SDL_DestroyTexture(gPanelTex);
    if (gBtnSheet) SDL_DestroyTexture(gBtnSheet);
    if (gResTilesTex) SDL_DestroyTexture(gResTilesTex);
    if (gBriefingScreenTex) SDL_DestroyTexture(gBriefingScreenTex);
    gPanelTex = nullptr;
    gBtnSheet = nullptr;
    gResTilesTex = nullptr;
    gBriefingScreenTex = nullptr;
    gBriefingScreenPath.clear();
}

// Рисует подсказку и сведения о выделенном юните.
//
// Логика: вверху слева — строка управления, ниже — тип, здоровье и действие
// выделенного юнита. Если ничего не выделено, показывается только подсказка.
//
// Вход: ren; font — шрифт игры; sim — состояние; selectedId; catalog, rules.
void drawHud(SDL_Renderer* ren, br::FontAtlas& font, const br::SimState& sim,
             const std::vector<int>& selection, const br::UnitCatalog& catalog,
             const br::Rules& rules, int groupIndex, int playerSide,
             const std::string& hoverText) {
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

        info = name + ", здоровье " + std::to_string(u->hp) + ", " + action;
        if (selection.size() > 1)
            info += ", выделено " + std::to_string(selection.size());
        if (groupIndex >= 0)
            info += ", группа " + std::to_string((groupIndex + 1) % 10);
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
    const int wHover = hoverText.empty() ? 0 : font.textWidth(hoverText, 1);
    int width = std::max({wHint, wInfo, wRes, wHover}) + 12;

    const float panelH = hoverText.empty() ? 50.0f : 66.0f;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 150);
    const SDL_FRect panel{4.0f, 6.0f, float(width), panelH};
    SDL_RenderFillRect(ren, &panel);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    font.draw(ren, 8.0f, 10.0f, 1, hint, SDL_Color{255, 255, 255, 255});
    font.draw(ren, 8.0f, 26.0f, 1, res, SDL_Color{140, 220, 255, 255});
    if (!u) {
        font.draw(ren, 8.0f, 42.0f, 1, info, SDL_Color{170, 170, 170, 255});
    } else {
        font.draw(ren, 8.0f, 42.0f, 1, info, SDL_Color{255, 255, 96, 255});
    }

    if (!hoverText.empty()) {
        font.draw(ren, 8.0f, 58.0f, 1, hoverText,
                  SDL_Color{210, 240, 200, 255});
    }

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
                                     int selectedBuilding, int side,
                                     const br::FogState* fog) {
    std::vector<CmdButton> out;

    auto checkCost = [&](CmdButton& b) {
        if (!b.enabled) return;
        if (b.money <= 0 && b.wood <= 0) return;
        if (side < 0 || std::size_t(side) >= sim.pools.size()) return;
        const br::ResourcePool& pool = sim.pools[std::size_t(side)];
        if (b.money > 0 && pool.amount(side, pool.kindOfRole("money")) < b.money) {
            b.enabled = false;
            b.disabledReason = "не хватает золота";
            return;
        }
        if (b.wood > 0 && pool.amount(side, pool.kindOfRole("wood")) < b.wood) {
            b.enabled = false;
            b.disabledReason = "не хватает леса";
        }
    };

    auto missingRequirement = [&](const br::UnitStats* st) -> std::string {
        if (!st) return {};
        for (const std::string& key : st->requiredBuildings) {
            bool found = false;
            const char* needName = key.c_str();
            for (const br::BuildingState& bs : sim.buildings) {
                if (!bs.alive || bs.owner != side || bs.buildProgress > 0)
                    continue;
                const br::BuildingInfo* info = content.rules.building(bs.type);
                if (info && info->key == key) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (const br::BuildingInfo& bi : content.rules.buildings)
                    if (bi.key == key) needName = bi.name.c_str();
                return std::string("нужно: ") + needName;
            }
        }
        return {};
    };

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
        if (branch >= 0) {
            const int baseIcon =
                (a.iconBase >= 0) ? a.iconBase : branchIcon(a.branch);
            if (baseIcon >= 0) b.icon = baseIcon + branchLevel;
        }

        // hTOWER/kTOWER: в крепости доступны только первые N слотов найма.
        if (b.kind == CmdKind::Hire && content.limits.valid &&
            (side == 0 || side == 1)) {
            const int towerCap = content.limits.sides[side].tower;
            int fortSlotRank = 0;
            if (a.arg == 4 || a.arg == 13) fortSlotRank = 1;
            else if (a.arg == 3 || a.arg == 12) fortSlotRank = 2;
            else if (a.arg == 8 || a.arg == 17) fortSlotRank = 3;
            else if (a.arg == 7 || a.arg == 16) fortSlotRank = 4;
            if (fortSlotRank > 0 && towerCap > 0 && fortSlotRank > towerCap) {
                out.push_back(CmdButton{});
                return;
            }
        }

        bool reqOk = true;
        if (!a.requiredBuilding.empty()) {
            reqOk = false;
            for (const br::BuildingState& bs : sim.buildings) {
                if (!bs.alive || bs.owner != side || bs.buildProgress > 0)
                    continue;
                const br::BuildingInfo* info = content.rules.building(bs.type);
                if (info && info->key == a.requiredBuilding) { reqOk = true; break; }
            }
        }
        // Для найма сохраняем фиксированный слот и показываем причину блокировки;
        // остальные команды без требуемого здания просто скрываем.
        if (!reqOk) {
            if (b.kind == CmdKind::Hire || b.kind == CmdKind::Page)
                out.push_back(CmdButton{});
            return;
        }
        const bool techOk =
            a.minLevel <= 0 || (branch >= 0 && branchLevel >= a.minLevel);
        b.enabled = reqOk && techOk;
        if (!techOk) {
            b.disabledReason = "не изучено";
        }

        if (b.kind == CmdKind::HarvestMenu) {
            for (int id : selection) {
                const br::UnitState* u = sim.findUnit(id);
                if (u && u->alive &&
                    (u->carryAmount > 0 || u->type == 1 || u->type == 2 ||
                     u->type == 10 || u->type == 11)) {
                    b.enabled = false;
                    b.disabledReason = "руки заняты грузом";
                    break;
                }
            }
        }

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
            if (!techOk) {
                b.disabledReason = "не изучено";
            } else if (!hasMana) {
                b.disabledReason = "мало маны";
            }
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
                             bi.key == "sawmill_kungi")
                        b1Rank = 2;

                    int b2Rank = 0;
                    if (bi.key == "church" || bi.key == "shrine") b2Rank = 1;
                    else if (bi.key == "smith" || bi.key == "smith_kungi")
                        b2Rank = 2;
                    else if (bi.key == "stable" || bi.key == "pen")
                        b2Rank = 3;
                    else if (bi.key == "tower" || bi.key == "tower_kungi")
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
                checkCost(b);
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
            const std::string missing = missingRequirement(st);
            if (!missing.empty()) {
                b.enabled = false;
                b.disabledReason = missing;
            }
            checkCost(b);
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
            if (!techOk || step.time <= 0 || target != current + 1) {
                b.enabled = false;
                b.disabledReason = (current >= target) ? "изучено" : "не изучено";
            }
            const std::size_t rIdx = std::size_t((side & 1) * 7 + branch);
            if (rIdx < sim.researchTicks.size() && sim.researchTicks[rIdx] > 0 &&
                target == current + 1 && step.time > 0) {
                b.enabled = false;
                b.disabledReason = "идёт исследование";
                b.progress = std::clamp(
                    1.0f - float(sim.researchTicks[rIdx]) / float(step.time),
                    0.0f, 1.0f);
            }
            if (b.name.empty()) {
                if (const br::Research* r = br::findResearch(content.tech, a.key))
                    b.name = r->name;
            }
            if (b.icon < 0) b.icon = branchIcon(a.key) + target;
            checkCost(b);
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
            int houses = 0;
            for (const br::BuildingState& bs : sim.buildings) {
                if (!bs.alive || bs.owner != side || bs.buildProgress > 0)
                    continue;
                const br::BuildingInfo* bi = content.rules.building(bs.type);
                if (bi && (bi->key == "hut" || bi->key == "shack")) ++houses;
            }
            const int foodCap = 4 * houses + 1;
            int people = 0;
            for (const br::UnitState& u : sim.units)
                if (u.alive && u.owner == side && u.type < 18) ++people;
            for (const br::BuildingState& bs : sim.buildings) {
                if (!bs.alive || bs.owner != side) continue;
                if (bs.produceType >= 0 && bs.produceType < 18) ++people;
                for (int qt : bs.queue)
                    if (qt < 18) ++people;
            }
            auto fmt2 = [](int v) {
                return (v < 10 && v >= 0 ? "0" : "") + std::to_string(v);
            };
            b.infoKind = (a.key == "people") ? 1 : 0;
            b.name = (b.infoKind == 1) ? ("Люди: " + fmt2(people))
                                       : ("Пища: " + fmt2(foodCap));
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Path) {
            b.money = 50;
            checkCost(b);
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Wall) {
            if (content.limits.valid && (side == 0 || side == 1) &&
                content.limits.sides[side].wall == 0)
                return;
            b.money = 100;
            b.wood = 75;
            checkCost(b);
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Harvest) {
            const bool mine = (a.arg != 0);
            const bool known = br::hasKnownHarvestSource(sim, content, mine, fog);
            if (!known) {
                b.enabled = false;
                b.disabledReason = "не разведано";
            }
            out.push_back(b);
            return;
        }
        if (b.kind == CmdKind::Shield) {
            const int lvl =
                (branch >= 0) ? branchLevel : br::researchLevel(sim, side, 2);
            if (b.name.empty())
                b.name = "Защита (ур. " + std::to_string(lvl) + ")";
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
                if (const br::UnitStats* st = content.rules.unit(t)) {
                    b.money = st->hireCost;
                    b.wood = st->hireWood;
                    b.name = st->name;
                }
                checkCost(b);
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
        if (bstate->owner != side) return out;
        const br::BuildingInfo* bi = content.rules.building(bstate->type);
        if (!bi) return out;

        // Строящееся здание: панель оставляет только «Отмену» в шестом слоте,
        // остальные пустые.
        if (bstate->buildProgress > 0) {
            out.assign(5, CmdButton{});
            CmdButton cancel;
            cancel.kind = CmdKind::Cancel;
            cancel.arg = -1;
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

        // Во время активного заказа активна только кнопка текущего типа,
        // остальные кнопки здания блокируются до завершения очереди.
        for (CmdButton& cb : out) {
            if (cb.kind == CmdKind::Hire) {
                if (bstate->produceType >= 0 &&
                    cb.arg != bstate->produceType) {
                    cb.enabled = false;
                    cb.disabledReason = "идёт производство";
                    continue;
                }
                if (cb.enabled) {
                    std::string why;
                    if (!br::canQueueProduce(sim, content, bstate->id, cb.arg,
                                             &why, true)) {
                        cb.enabled = false;
                        cb.disabledReason = why;
                    }
                }
                if (bstate->produceType == cb.arg) {
                    const br::UnitStats* ust = content.rules.unit(cb.arg);
                    const int totalHire =
                        (ust && ust->hireTicks > 0) ? ust->hireTicks : 100;
                    cb.progress = std::clamp(
                        1.0f - float(bstate->produceTicksLeft) /
                                   float(totalHire),
                        0.0f, 1.0f);
                }
            } else if (bstate->produceType >= 0 &&
                       cb.kind != CmdKind::Cancel &&
                       cb.kind != CmdKind::None) {
                cb.enabled = false;
                cb.disabledReason = "идёт производство";
            }
        }
        // Во время производства «Отмена» должна оставаться в шестом слоте.
        if (bstate->produceType >= 0) {
            CmdButton cancel;
            bool hasCancel = false;
            for (std::size_t i = 0; i < out.size();) {
                if (out[i].kind == CmdKind::Cancel) {
                    cancel = out[i];
                    hasCancel = true;
                    out.erase(out.begin() + std::ptrdiff_t(i));
                } else {
                    ++i;
                }
            }
            int currentIdx = -1;
            for (std::size_t i = 0; i < out.size(); ++i)
                if (out[i].kind == CmdKind::Hire &&
                    out[i].arg == bstate->produceType)
                    currentIdx = int(i);
            if (out.size() > 5) {
                if (currentIdx >= 5)
                    out[4] = out[std::size_t(currentIdx)];
                out.resize(5);
            }
            while (out.size() < 5) out.push_back(CmdButton{});
            if (!hasCancel) {
                cancel.kind = CmdKind::Cancel;
                cancel.arg = -1;
                cancel.name = "Отмена";
                cancel.icon = gUi.buttons.cancel;
            }
            out.push_back(cancel);
        }

        // Активное исследование: «Отмена» в 6-м слоте, arg — номер ветки.
        int activeResearchBranch = -1;
        for (const CmdButton& cb : out) {
            if (cb.kind != CmdKind::Research) continue;
            const std::size_t rIdx =
                std::size_t((side & 1) * 7 + cb.arg);
            if (rIdx < sim.researchTicks.size() &&
                sim.researchTicks[rIdx] > 0) {
                activeResearchBranch = cb.arg;
                break;
            }
        }
        if (activeResearchBranch >= 0) {
            while (out.size() < 6) out.push_back(CmdButton{});
            if (out.size() > 6) out.resize(6);
            CmdButton cancel;
            cancel.kind = CmdKind::Cancel;
            cancel.arg = activeResearchBranch;
            cancel.name = "Отмена исследования";
            cancel.icon = gUi.buttons.cancel;
            out[5] = cancel;
        }

        // Панель здания всегда занимает шесть слотов: пустые — CmdKind::None.
        while (out.size() < 6) out.push_back(CmdButton{});
        if (out.size() > 6) out.resize(6);
        return out;
    }

    const br::UnitState* first = nullptr;
    for (int id : selection) {
        for (const br::UnitState& x : sim.units)
            if (x.id == id && x.alive) { first = &x; break; }
        if (first) break;
    }
    if (!first || first->owner != side) return out;

    const auto it = content.unitMenu.byType.find(first->type);
    if (it == content.unitMenu.byType.end()) return out;

    const std::vector<br::MenuAction>* actions = &it->second.main;
    if (gApp.cmdPage != 0) {
        const auto page = it->second.pages.find(gApp.cmdPage);
        if (page != it->second.pages.end()) actions = &page->second;
    }
    for (const br::MenuAction& a : *actions) addAction(a);

    bool anyMoveOnly = false;
    bool anyHold = false;
    for (int id : selection) {
        const br::UnitState* u = sim.findUnit(id);
        if (!u || !u->alive || u->owner != side) continue;
        if (u->stance == br::UnitStance::MoveOnly) anyMoveOnly = true;
        if (u->stance == br::UnitStance::Hold) anyHold = true;
    }
    for (CmdButton& cb : out) {
        if (cb.kind == CmdKind::Move && anyMoveOnly) cb.active = true;
        if (cb.kind == CmdKind::Hold && anyHold) cb.active = true;
    }
    return out;
}

// Ждёт ли кнопка клика по карте: её режим приказа уже выбран.
//
// Вход: button. Выход: true, если gApp.pending* соответствует этой кнопке.
bool commandAwaitsTarget(const CmdButton& button) {
    if (button.active) return true;
    switch (button.kind) {
        case CmdKind::Move: return gApp.pendingOrder == 1;
        case CmdKind::Attack: return gApp.pendingOrder == 2;
        case CmdKind::Repair: return gApp.pendingOrder == 3;
        case CmdKind::Path: return gApp.pendingPath;
        case CmdKind::Wall: return gApp.pendingWall;
        case CmdKind::Spell: return gApp.pendingSpell == button.arg;
        default: return false;
    }
}

// Рисует панель команд внизу справа и возвращает прямоугольники кнопок.
//
// Логика (как в оригинале): кнопки идут сеткой 3 в ряд и 2 ряда, каждая с
// рамкой; иконка внутри — тайл здания или кадр спрайта юнита, под ней цена.
// Сверху — обратная связь: наведение, удержание ЛКМ/активный приказ и
// недоступность (см. ui/hud.h).
std::vector<SDL_FRect> drawCommands(SDL_Renderer* ren, br::FontAtlas& font,
                                    br::UnitAtlas& units, br::TileAtlas& atlas,
                                    const std::vector<CmdButton>& buttons,
                                    const UiButtonGrid& grid, float px0,
                                    float py0, float s, int playerGold,
                                    int playerWood) {
    std::vector<SDL_FRect> rects;
    // Клетки сетки в координатах спрайта панели — из ui.json (unit_buttons
    // или building_buttons).
    const std::array<int, 2>& cellX = grid.x;
    const std::array<int, 3>& cellY = grid.y;
    const float cellSize = float(grid.size);

    // Курсор в координатах рендерера: SDL_GetMouseState отдаёт оконные
    // координаты, их надо перевести с учётом масштаба и вьюпорта. Если
    // курсор вне окна, наведение не считаем — иначе кнопка «залипнет».
    float rawMx = 0.0f;
    float rawMy = 0.0f;
    const SDL_MouseButtonFlags mouseButtons = SDL_GetMouseState(&rawMx, &rawMy);
    float mx = rawMx;
    float my = rawMy;
    if (!SDL_RenderCoordinatesFromWindow(ren, rawMx, rawMy, &mx, &my)) {
        mx = rawMx;
        my = rawMy;
    }
    const bool lmbDown = (mouseButtons & SDL_BUTTON_LMASK) != 0;
    const bool mouseOverWindow = SDL_GetMouseFocus() != nullptr;
    int hoveredIndex = -1;

    // Информационное меню (Изба / Амбар): две широкие строки «Пища: XX» и
    // «Люди: YY» поверх верхних двух рядов без квадратных рамок кнопок.
    bool isInfoMenu = false;
    int foodIdx = -1;
    int peopleIdx = -1;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].kind != CmdKind::Info) continue;
        isInfoMenu = true;
        if (buttons[i].infoKind == 1 && peopleIdx < 0) peopleIdx = int(i);
        else if (buttons[i].infoKind == 0 && foodIdx < 0) foodIdx = int(i);
    }
    if (isInfoMenu) {
        const float boxX = px0 + float(cellX[0] + 1) * s;
        const float boxW =
            float(cellX[1] - cellX[0]) * s + cellSize * s;
        const float boxH = cellSize * s;

        // Извлекаем двузначное число из конца строки ("Пища: 05" -> "05").
        auto extractValue = [](const std::string& line) -> std::string {
            const std::size_t colon = line.find(':');
            if (colon == std::string::npos) return line;
            std::size_t pos = colon + 1;
            while (pos < line.size() && line[pos] == ' ') ++pos;
            return line.substr(pos);
        };

        auto drawInfoRow = [&](int rowIdx, int btnIdx, bool isPeople) {
            if (btnIdx < 0) return;
            const std::string& line = buttons[std::size_t(btnIdx)].name;
            const float boxY = py0 + float(cellY[rowIdx]) * s;
            const SDL_FRect box{boxX, boxY, boxW, boxH};

            if (gBtnSheet) {
                // В листе кнопок (240x240, 10x10 тайлов по 24 px) в 7-й строке
                // (y = 168) последние 3 тайла (x = 168..240, 72 px) образуют
                // две плашки по 36x24 px: «Люди» (168..204) и «Пища:» (204..240).
                const int cell = gUi.panel.buttonSprite;
                const int cols = gUi.panel.buttonColumns;
                const int baseTile = gUi.buttons.infoPeople; // 77
                const float sheetX =
                    float((baseTile % cols) * cell) + (isPeople ? 0.0f : 36.0f);
                const float sheetY = float((baseTile / cols) * cell);
                const SDL_FRect src{sheetX, sheetY, 36.0f, float(cell)};

                // Левая часть плашки — спрайт из листа, правая — поле под число.
                const float labelW = std::min(boxW * 0.68f, 36.0f * s);
                const SDL_FRect dstLabel{boxX, boxY, labelW, boxH};
                SDL_RenderTexture(ren, gBtnSheet, &src, &dstLabel);

                const SDL_FRect dstVal{boxX + labelW, boxY,
                                       boxW - labelW, boxH};
                SDL_SetRenderDrawColor(ren, 255, 255, 165, 255);
                SDL_RenderFillRect(ren, &dstVal);
                SDL_SetRenderDrawColor(ren, 20, 18, 12, 255);
                SDL_RenderRect(ren, &box);

                const std::string val = extractValue(line);
                int textScale = 2;
                if (float(font.textWidth(val, textScale)) > dstVal.w - 4.0f)
                    textScale = 1;
                const float tw = float(font.textWidth(val, textScale));
                const float th = float(br::FontAtlas::textHeight(textScale));
                font.draw(ren, dstVal.x + (dstVal.w - tw) * 0.5f,
                          dstVal.y + (dstVal.h - th) * 0.5f, textScale, val,
                          SDL_Color{15, 15, 15, 255});
            } else {
                SDL_SetRenderDrawColor(ren, 255, 255, 165, 255);
                SDL_RenderFillRect(ren, &box);
                SDL_SetRenderDrawColor(ren, 20, 18, 12, 255);
                SDL_RenderRect(ren, &box);
                int textScale = 2;
                if (float(font.textWidth(line, textScale)) > boxW - 12.0f)
                    textScale = 1;
                const float tw = float(font.textWidth(line, textScale));
                const float th = float(br::FontAtlas::textHeight(textScale));
                font.draw(ren, boxX + (boxW - tw) * 0.5f,
                          boxY + (boxH - th) * 0.5f, textScale, line,
                          SDL_Color{15, 15, 15, 255});
            }
        };

        drawInfoRow(0, foodIdx, false);
        drawInfoRow(1, peopleIdx, true);

        // Привязываем прямоугольники попадания мыши к широким плашкам
        // обоих рядов, чтобы клик по второй строке перехватывался панелью
        // и не снимал выделение избы.
        rects.resize(buttons.size(), SDL_FRect{0, 0, 0, 0});
        if (foodIdx >= 0 && std::size_t(foodIdx) < rects.size())
            rects[std::size_t(foodIdx)] =
                SDL_FRect{boxX, py0 + float(cellY[0]) * s, boxW, boxH};
        if (peopleIdx >= 0 && std::size_t(peopleIdx) < rects.size())
            rects[std::size_t(peopleIdx)] =
                SDL_FRect{boxX, py0 + float(cellY[1]) * s, boxW, boxH};
        return rects;
    }

    for (std::size_t i = 0; i < buttons.size() && i < 6; ++i) {
        const int col = int(i) % 2;
        const int row = int(i) / 2;
        const SDL_FRect r{px0 + float(cellX[col]) * s,
                          py0 + float(cellY[row]) * s, cellSize * s,
                          cellSize * s};
        rects.push_back(r);

        // Пустой слот: ничего не рисуем, оставляя видимым фон панели.
        if (buttons[i].kind == CmdKind::None)
            continue;

        const bool overButton =
            mouseOverWindow && buttons[i].kind != CmdKind::None &&
            mx >= r.x && mx <= r.x + r.w && my >= r.y && my <= r.y + r.h;
        if (overButton) hoveredIndex = int(i);

        const bool isPassive = (buttons[i].kind == CmdKind::Shield);
        const bool hovered = !isPassive && overButton && buttons[i].enabled;
        const bool active =
            !isPassive &&
            buttons[i].enabled &&
            (buttons[i].active || commandAwaitsTarget(buttons[i]));
        const bool pressed = (hovered && lmbDown && !gApp.boxActive) || active;

        // 1. Фон кнопки.
        if (!buttons[i].enabled) {
            SDL_SetRenderDrawColor(ren, 35, 30, 25, 255);
        } else if (pressed) {
            SDL_SetRenderDrawColor(ren, 130, 105, 30, 255);
        } else if (hovered) {
            SDL_SetRenderDrawColor(ren, 95, 82, 30, 255);
        } else {
            SDL_SetRenderDrawColor(ren, 70, 60, 20, 255);
        }
        SDL_RenderFillRect(ren, &r);

        // 2. Иконка: при нажатии «вдавливается» на 1.5 px вниз-вправо и
        //    подсвечивается тёплым оттенком; недоступная — затемняется.
        const float shift = pressed ? 1.5f : 0.0f;
        const SDL_FRect iconRect{r.x + shift, r.y + shift, r.w - shift,
                                 r.h - shift};

        Uint8 modR = 255;
        Uint8 modG = 255;
        Uint8 modB = 255;
        if (!buttons[i].enabled) {
            modR = 110;
            modG = 110;
            modB = 110;
        } else if (pressed) {
            modR = 255;
            modG = 240;
            modB = 160;
        } else if (hovered) {
            modR = 255;
            modG = 250;
            modB = 210;
        }

        if (gBtnSheet && buttons[i].icon >= 0) {
            // Пиктограмма из листа: индекс = row * columns + col.
            const int cell = gUi.panel.buttonSprite;
            const int cols = gUi.panel.buttonColumns;
            const SDL_FRect src{float((buttons[i].icon % cols) * cell),
                                float((buttons[i].icon / cols) * cell),
                                float(cell), float(cell)};
            SDL_SetTextureColorMod(gBtnSheet, modR, modG, modB);
            SDL_RenderTexture(ren, gBtnSheet, &src, &iconRect);
            SDL_SetTextureColorMod(gBtnSheet, 255, 255, 255);
        } else if (buttons[i].tile > 0) {
            const SDL_FRect src = atlas.srcRect(buttons[i].tile);
            SDL_SetTextureColorMod(atlas.texture(), modR, modG, modB);
            SDL_RenderTexture(ren, atlas.texture(), &src, &iconRect);
            SDL_SetTextureColorMod(atlas.texture(), 255, 255, 255);
        } else if (buttons[i].unitType >= 0) {
            SDL_Texture* tex = units.texture(buttons[i].owner);
            const SDL_FRect src = units.srcRect(buttons[i].unitType, 0);
            SDL_SetTextureColorMod(tex, modR, modG, modB);
            SDL_RenderTexture(ren, tex, &src, &iconRect);
            SDL_SetTextureColorMod(tex, 255, 255, 255);
        } else {
            // Без иконки (команды вроде «Идти») — пишем название в кнопке.
            SDL_Color textColor{255, 255, 255, 255};
            if (!buttons[i].enabled) {
                textColor = SDL_Color{120, 120, 120, 255};
            } else if (pressed) {
                textColor = SDL_Color{255, 240, 170, 255};
            } else if (hovered) {
                textColor = SDL_Color{255, 250, 210, 255};
            }
            font.draw(ren, iconRect.x + 2.0f, iconRect.y + 4.0f, 1,
                      buttons[i].name, textColor);
        }

        // 3. Полупрозрачный тёплый блик при удержании/активном приказе.
        if (pressed) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 255, 235, 110, 70);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

        // 3.5. Полоска прогресса найма в верхней части кнопки активного заказа.
        if (buttons[i].progress >= 0.0f) {
            const float barH = 3.0f;
            const SDL_FRect pBack{r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, barH};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 15, 18, 24, 220);
            SDL_RenderFillRect(ren, &pBack);
            float fillW = (r.w - 2.0f) * buttons[i].progress;
            if (fillW < 1.0f && buttons[i].progress > 0.0f) fillW = 1.0f;
            if (fillW > 0.0f) {
                const SDL_FRect pFill{r.x + 1.0f, r.y + 1.0f, fillW, barH};
                if (buttons[i].kind == CmdKind::Research)
                    SDL_SetRenderDrawColor(ren, 255, 210, 70, 255);
                else
                    SDL_SetRenderDrawColor(ren, 90, 210, 255, 255);
                SDL_RenderFillRect(ren, &pFill);
            }
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

        if (!buttons[i].hotkeyLabel.empty()) {
            const std::string& hk = buttons[i].hotkeyLabel;
            const float hkTop =
                r.y + (buttons[i].progress >= 0.0f ? 5.0f : 2.0f);
            const float hkLeft = r.x + 2.0f;
            const float hkPadX = 3.0f;
            const float hkW = float(font.textWidth(hk, 1)) + hkPadX * 2.0f;
            const float hkH =
                float(br::FontAtlas::textHeight(1)) + 4.0f;
            const SDL_FRect hkBase{hkLeft, hkTop + 1.5f, hkW, hkH};
            SDL_SetRenderDrawColor(ren, 18, 20, 28, 240);
            SDL_RenderFillRect(ren, &hkBase);
            const SDL_FRect hkCap{hkLeft, hkTop, hkW, hkH - 1.0f};
            SDL_SetRenderDrawColor(ren, buttons[i].enabled ? 48 : 34,
                                   buttons[i].enabled ? 53 : 37,
                                   buttons[i].enabled ? 74 : 48, 245);
            SDL_RenderFillRect(ren, &hkCap);
            SDL_SetRenderDrawColor(ren, buttons[i].enabled ? 235 : 130,
                                   buttons[i].enabled ? 195 : 115,
                                   buttons[i].enabled ? 65 : 55, 255);
            SDL_RenderRect(ren, &hkCap);
            font.draw(ren, hkLeft + hkPadX, hkTop + 1.5f, 1, hk,
                      buttons[i].enabled
                          ? SDL_Color{255, 240, 145, 255}
                          : SDL_Color{150, 150, 150, 255});
        }
        // Счётчик заказов: контрастная цифра в левом нижнем углу.
        if (buttons[i].queued > 0) {
            const std::string count = std::to_string(buttons[i].queued);
            const UiQueueBadge& qb = gUi.panel.queueBadge;
            const int textScale = SDL_max(1, qb.scale);
            const int tw = font.textWidth(count, textScale);
            const int th = br::FontAtlas::textHeight(textScale);
            const float ox = float(qb.offsetX);
            const float oy = float(qb.offsetY);

            const bool right = qb.align.find("right") != std::string::npos;
            const bool top = qb.align.find("top") != std::string::npos;

            const float bx = right
                                 ? (r.x + r.w - float(tw) - ox)
                                 : (r.x + ox);
            const float by = top
                                 ? (r.y + oy)
                                 : (r.y + r.h - float(th) - oy);

            const SDL_FRect badge{bx - 2.0f, by - 2.0f,
                                  float(tw + 4), float(th + 4)};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 215);
            SDL_RenderFillRect(ren, &badge);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            font.draw(ren, bx, by, textScale, count,
                      SDL_Color{255, 240, 120, 255});
        }

        // 4. Рамка: наведение — двойная золотистая, нажатие/приказ — яркая,
        //    недоступность — тусклая.
        if (commandAwaitsTarget(buttons[i])) {
            SDL_SetRenderDrawColor(ren, 235, 195, 65, 255);
            SDL_RenderRect(ren, &r);
            const SDL_FRect inner{r.x + 1.0f, r.y + 1.0f, r.w - 2.0f,
                                  r.h - 2.0f};
            SDL_RenderRect(ren, &inner);
        }
    }

    // Всплывающая подсказка поверх кнопок правой панели. Рисуем после
    // цикла, иначе следующая кнопка перекроет рамку.
    if (hoveredIndex >= 0) {
        const CmdButton& hb = buttons[std::size_t(hoveredIndex)];
        const std::string tip = commandTooltip(hb);
        if (!tip.empty()) {
            const SDL_FRect& btn = rects[std::size_t(hoveredIndex)];
            const float padX = 6.0f;
            const float padY = 4.0f;
            const float lineH = float(br::FontAtlas::textHeight(1));
            const float titleW = float(font.textWidth(tip, 1));

            const bool hasCost = (hb.money > 0 || hb.wood > 0);
            const UiResourcesBar& rb = gUi.panel.resourcesBar;
            const float iconSz = 14.0f;
            const float iconGap = 4.0f;
            const float pairGap = 10.0f;
            const float rowGap = 4.0f;

            const std::string goldStr =
                (hb.money > 0) ? std::to_string(hb.money) : std::string();
            const std::string woodStr =
                (hb.wood > 0) ? std::to_string(hb.wood) : std::string();

            float costRowW = 0.0f;
            if (hb.money > 0) {
                costRowW += iconSz + iconGap +
                            float(font.textWidth(goldStr, 1));
            }
            if (hb.wood > 0) {
                if (costRowW > 0.0f) costRowW += pairGap;
                costRowW += iconSz + iconGap +
                            float(font.textWidth(woodStr, 1));
            }

            const float contentW = std::max(titleW, costRowW);
            const float costRowH = hasCost ? std::max(lineH, iconSz) : 0.0f;
            const float boxW = contentW + padX * 2.0f;
            const float boxH =
                padY * 2.0f + lineH + (hasCost ? (rowGap + costRowH) : 0.0f);

            // Панель прижата вправо, поэтому ставим подсказку слева от
            // кнопки и зажимаем в границах экрана.
            float bx = btn.x - boxW - 6.0f;
            float by = btn.y + (btn.h - boxH) * 0.5f;
            bx = SDL_clamp(bx, 4.0f, float(kWidth) - boxW - 4.0f);
            by = SDL_clamp(by, 4.0f, float(kHeight) - boxH - 4.0f);

            const SDL_FRect box{bx, by, boxW, boxH};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
            SDL_RenderFillRect(ren, &box);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

            SDL_SetRenderDrawColor(ren, hb.enabled ? 255 : 130,
                                   hb.enabled ? 220 : 120,
                                   hb.enabled ? 60 : 70, 255);
            SDL_RenderRect(ren, &box);

            const SDL_Color textColor = hb.enabled
                                            ? SDL_Color{235, 235, 235, 255}
                                            : SDL_Color{160, 160, 160, 255};
            font.draw(ren, bx + padX, by + padY, 1, tip, textColor);

            if (hasCost) {
                float cx = bx + padX;
                const float rowY = by + padY + lineH + rowGap;
                const float iconY = rowY + (costRowH - iconSz) * 0.5f;
                const float textY = rowY + (costRowH - lineH) * 0.5f;

                if (hb.money > 0) {
                    if (gResTilesTex) {
                        const SDL_FRect srcGold{float(rb.goldSrcX), 0.0f,
                                                float(rb.srcSize),
                                                float(rb.srcSize)};
                        const SDL_FRect dstGold{cx, iconY, iconSz, iconSz};
                        SDL_RenderTexture(ren, gResTilesTex, &srcGold, &dstGold);
                    }
                    cx += iconSz + iconGap;
                    const SDL_Color gCol = (playerGold >= hb.money)
                                               ? gUi.colors.gold
                                               : SDL_Color{255, 110, 110, 255};
                    font.draw(ren, cx, textY, 1, goldStr, gCol);
                    cx += float(font.textWidth(goldStr, 1)) + pairGap;
                }

                if (hb.wood > 0) {
                    if (gResTilesTex) {
                        const SDL_FRect srcWood{float(rb.woodSrcX), 0.0f,
                                                float(rb.srcSize),
                                                float(rb.srcSize)};
                        const SDL_FRect dstWood{cx, iconY, iconSz, iconSz};
                        SDL_RenderTexture(ren, gResTilesTex, &srcWood, &dstWood);
                    }
                    cx += iconSz + iconGap;
                    const SDL_Color wCol = (playerWood >= hb.wood)
                                               ? gUi.colors.wood
                                               : SDL_Color{255, 110, 110, 255};
                    font.draw(ren, cx, textY, 1, woodStr, wCol);
                }
            }
        }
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
            int playerSide, const br::FogState* fog,
            const br::KeyConfig* keys) {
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
    if (shown == 0)
        font.draw(ren, float(bottom.textX), panelY + 24.0f, 1, "отряд не выбран",
                  SDL_Color{150, 150, 150, 255});
    else
        font.draw(ren, float(bottom.textX),
                  panelY + float(bottom.hpY + bottom.hpH) + 3.0f, 1,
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
                      "ЛКМ — заказ +1, Shift+ЛКМ — +5, ПКМ — отмена",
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
    const PanelFrame pf = panelFrame();
    const float s = pf.scale;
    const float px0 = pf.x;
    const float py0 = pf.y;

    // Вся правая колонка непрозрачна, включая поля центрирования.
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    const SDL_FRect fullCol{px0, 0.0f, pf.w, float(kHeight)};
    SDL_RenderFillRect(ren, &fullCol);

    if (gPanelTex) {
        const SDL_FRect dst{px0, py0, pf.w, pf.h};
        SDL_RenderTexture(ren, gPanelTex, nullptr, &dst);
    } else {
        SDL_SetRenderDrawColor(ren, 20, 20, 20, 255);
        const SDL_FRect dst{px0, py0, pf.w, pf.h};
        SDL_RenderFillRect(ren, &dst);
    }

    // Ресурсы игрока: новый блок слева от панели или старый WBAR-вариант.
    const int side = playerSide;
    const int gold = sim.pools.empty()
                         ? 0
                         : sim.pools[std::size_t(side)].amount(
                               side, sim.pools[std::size_t(side)]
                                         .kindOfRole("money"));
    const int wood = sim.pools.empty()
                         ? 0
                         : sim.pools[std::size_t(side)].amount(
                               side, sim.pools[std::size_t(side)]
                                         .kindOfRole("wood"));
    const UiResourcesBar& rb = panel.resourcesBar;
    if (rb.enabled) {
        const int digits = sim.pools.empty()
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
            minimapRectOnScreen(gUi.minimap, kWidth, kHeight);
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
            boxX = std::min(float(kWidth) - contentW - 4.0f,
                            pf.x + (pf.w - contentW) * 0.5f);
            boxY = std::max(4.0f, panelTopY - boxH - 6.0f);
        } else {
            boxX = std::max(4.0f, px0 - contentW - float(rb.offsetFromPanel));
            boxY = float(rb.y);
        }
        boxX = SDL_clamp(boxX, 4.0f,
                         std::max(4.0f, float(kWidth) - boxW - 2.0f));

        const SDL_FRect box{boxX, boxY, boxW, boxH};
        gResourcesBarRect = box;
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

        if (gResTilesTex) {
            const SDL_FRect srcGold{float(rb.goldSrcX), 0.0f,
                                    float(rb.srcSize), float(rb.srcSize)};
            const SDL_FRect dstGold{startX, row1Y + (rowH - iconSz) * 0.5f,
                                    iconSz, iconSz};
            SDL_RenderTexture(ren, gResTilesTex, &srcGold, &dstGold);
        }
        font.draw(ren, startX + iconSz + iconTextGap,
                  row1Y + (rowH - textH) * 0.5f, tScale, goldStr,
                  gUi.colors.gold);

        if (gResTilesTex) {
            const SDL_FRect srcWood{float(rb.woodSrcX), 0.0f,
                                    float(rb.srcSize), float(rb.srcSize)};
            const SDL_FRect dstWood{startX, row2Y + (rowH - iconSz) * 0.5f,
                                    iconSz, iconSz};
            SDL_RenderTexture(ren, gResTilesTex, &srcWood, &dstWood);
        }
        font.draw(ren, startX + iconSz + iconTextGap,
                  row2Y + (rowH - textH) * 0.5f, tScale, woodStr,
                  gUi.colors.wood);

        // Всплывающая подсказка при наведении на плашку ресурсов.
        float rawMx = 0.0f;
        float rawMy = 0.0f;
        SDL_GetMouseState(&rawMx, &rawMy);
        float mx = rawMx;
        float my = rawMy;
        if (!SDL_RenderCoordinatesFromWindow(ren, rawMx, rawMy, &mx, &my)) {
            mx = rawMx;
            my = rawMy;
        }
        if (SDL_GetMouseFocus() != nullptr && mx >= box.x &&
            mx <= box.x + box.w && my >= box.y &&
            my <= box.y + box.h) {
            const std::string tip = "Золото: " + std::to_string(gold) +
                                    " / Лес: " + std::to_string(wood);
            const float padTipX = 6.0f;
            const float padTipY = 4.0f;
            const float tipW = float(font.textWidth(tip, 1)) + padTipX * 2.0f;
            const float tipH =
                float(br::FontAtlas::textHeight(1)) + padTipY * 2.0f;
            const float tipX =
                SDL_clamp(box.x + (box.w - tipW) * 0.5f, 4.0f,
                          std::max(4.0f, px0 - tipW - 4.0f));
            // Подсказка над плашкой; если сверху нет места — под ней.
            float tipY = box.y - tipH - 4.0f;
            if (tipY < 4.0f) tipY = box.y + box.h + 4.0f;
            tipY = SDL_clamp(tipY, 4.0f, float(kHeight) - tipH - 4.0f);

            const SDL_FRect tipBox{tipX, tipY, tipW, tipH};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
            SDL_RenderFillRect(ren, &tipBox);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren, 225, 185, 60, 255);
            SDL_RenderRect(ren, &tipBox);
            font.draw(ren, tipX + padTipX, tipY + padTipY, 1, tip,
                      SDL_Color{235, 235, 235, 255});
        }
    } else {
        gResourcesBarRect = SDL_FRect{0.0f, 0.0f, 0.0f, 0.0f};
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
        if (isBossTalabruk && gBtnSheet) {
            // hBUT = 74 -> 0-based индекс 73 в листе кнопок.
            const int bossIcon = 73;
            const int cell = gUi.panel.buttonSprite;
            const int cols = gUi.panel.buttonColumns;
            const SDL_FRect src{float((bossIcon % cols) * cell),
                                float((bossIcon / cols) * cell),
                                float(cell), float(cell)};
            SDL_RenderTexture(ren, gBtnSheet, &src, &dst);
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
            const float mR =
                SDL_clamp(float(pickedUnit->mana) / 240.0f, 0.0f, 1.0f);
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

    gCommands = buildCommands(sim, *contentRef, selection, selectedBuilding, side,
                              fog);
    {
        static const char* kDefaultSlots[6] = {"R", "T", "Y", "U", "I", "O"};
        for (std::size_t i = 0; i < 6 && i < gCommands.size(); ++i) {
            if (gCommands[i].kind == CmdKind::None) continue;
            if (gCommands[i].kind == CmdKind::Info) continue;
            if (gCommands[i].kind == CmdKind::Shield) continue;
            const char* name = kDefaultSlots[i];
            if (keys && !keys->commandSlots[i].empty()) {
                const char* n =
                    SDL_GetScancodeName(keys->commandSlots[i].keys.front());
                if (n && *n) name = n;
            }
            gCommands[i].hotkeyLabel = name;
        }
    }
    const UiButtonGrid& grid = (selectedBuilding >= 0)
                                   ? panel.buildingButtons
                                   : panel.unitButtons;
    gCommandRects = drawCommands(ren, font, units, *tileAtlasRef, gCommands,
                                 grid, px0, py0, s, gold, wood);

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

        float rawMx = 0.0f;
        float rawMy = 0.0f;
        SDL_GetMouseState(&rawMx, &rawMy);
        float mx = rawMx;
        float my = rawMy;
        if (!SDL_RenderCoordinatesFromWindow(ren, rawMx, rawMy, &mx, &my)) {
            mx = rawMx;
            my = rawMy;
        }
        const bool mouseOverWindow = SDL_GetMouseFocus() != nullptr;
        int hoveredLed = -1;

        const UiWbarLeds& wl = gUi.panel.wbarLeds;
        const int totalLeds = std::min(6, std::max(0, wl.cols * wl.rows));
        for (int idx = 0; idx < totalLeds; ++idx) {
            const SDL_FRect cell = wbarLedRect(idx);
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
            const float padX = 6.0f;
            const float padY = 4.0f;
            const float boxW = float(font.textWidth(tip, 1)) + padX * 2.0f;
            const float boxH = float(br::FontAtlas::textHeight(1)) + padY * 2.0f;
            const SDL_FRect cell = wbarLedRect(hoveredLed);
            const float bx = SDL_clamp(cell.x - boxW - 6.0f, 4.0f,
                                       float(kWidth) - boxW - 4.0f);
            const float by = SDL_clamp(cell.y + (cell.h - boxH) * 0.5f, 4.0f,
                                       float(kHeight) - boxH - 4.0f);
            const SDL_FRect box{bx, by, boxW, boxH};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
            SDL_RenderFillRect(ren, &box);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren, 255, 175, 40, 255);
            SDL_RenderRect(ren, &box);
            font.draw(ren, bx + padX, by + padY, 1, tip,
                      SDL_Color{235, 235, 235, 255});
        }
    }

    drawHelpButton(ren, font);
}

SDL_FRect wbarLedRect(int idx) {
    const UiWbarLeds& wl = gUi.panel.wbarLeds;
    const PanelFrame pf = panelFrame();
    const int cols = (wl.cols > 0) ? wl.cols : 3;
    const int col = idx % cols;
    const int row = idx / cols;
    return SDL_FRect{
        pf.x + float(wl.x + col * (wl.cellW + wl.gapX)) * pf.scale,
        pf.y + float(wl.y + row * (wl.cellH + wl.gapY)) * pf.scale,
        float(wl.cellW) * pf.scale, float(wl.cellH) * pf.scale};
}

SDL_FRect resourcesBarRect() {
    return gResourcesBarRect;
}

SDL_FRect helpButtonRect() {
    const float size = 24.0f;
    return SDL_FRect{float(kWidth) - size - 6.0f,
                     float(kHeight) - size - 6.0f, size, size};
}

void drawHelpButton(SDL_Renderer* ren, br::FontAtlas& font) {
    const SDL_FRect r = helpButtonRect();
    float rawMx = 0.0f;
    float rawMy = 0.0f;
    const SDL_MouseButtonFlags mb = SDL_GetMouseState(&rawMx, &rawMy);
    float mx = rawMx;
    float my = rawMy;
    if (!SDL_RenderCoordinatesFromWindow(ren, rawMx, rawMy, &mx, &my)) {
        mx = rawMx;
        my = rawMy;
    }
    const bool hovered = (SDL_GetMouseFocus() != nullptr) &&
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
        const float padX = 6.0f;
        const float padY = 4.0f;
        const float boxW = float(font.textWidth(tip, 1)) + padX * 2.0f;
        const float boxH = float(br::FontAtlas::textHeight(1)) + padY * 2.0f;
        const float bx = SDL_clamp(r.x - boxW - 6.0f, 4.0f,
                                   float(kWidth) - boxW - 4.0f);
        const float by = SDL_clamp(r.y + (r.h - boxH) * 0.5f, 4.0f,
                                   float(kHeight) - boxH - 4.0f);
        const SDL_FRect box{bx, by, boxW, boxH};
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
        SDL_RenderFillRect(ren, &box);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
        SDL_RenderRect(ren, &box);
        font.draw(ren, bx + padX, by + padY, 1, tip,
                  SDL_Color{235, 235, 235, 255});
    }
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

std::string briefingScreenFor(const std::string& campaign, int number) {
    if (number <= 0) return {};
    const std::vector<std::string>& list =
        (campaign == "kung") ? gUi.screens.briefingKung
                             : gUi.screens.briefingHuman;
    if (list.empty()) return {};
    const int idx = std::clamp(number - 1, 0, int(list.size()) - 1);
    return gUi.screens.resolve(list[std::size_t(idx)]);
}

void drawBriefing(SDL_Renderer* ren, br::FontAtlas& font,
                  const std::vector<std::string>& lines,
                  const std::string& title,
                  const std::string& levelLabel, int difficult,
                  int elapsedSeconds, const std::string& screenPath) {
    auto fmtTime = [](int sec) {
        if (sec < 0) sec = 0;
        const int m = sec / 60;
        const int s = sec % 60;
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%03d:%02d", m, s);
        return std::string(buf);
    };

    if (gBriefingScreenPath != screenPath) {
        if (gBriefingScreenTex) {
            SDL_DestroyTexture(gBriefingScreenTex);
            gBriefingScreenTex = nullptr;
        }
        gBriefingScreenPath = screenPath;
        if (!screenPath.empty()) {
            if (SDL_Surface* surf = SDL_LoadPNG(screenPath.c_str())) {
                gBriefingScreenTex = SDL_CreateTextureFromSurface(ren, surf);
                SDL_DestroySurface(surf);
                if (gBriefingScreenTex)
                    SDL_SetTextureScaleMode(gBriefingScreenTex,
                                            SDL_SCALEMODE_NEAREST);
            }
        }
    }

    const int textScale = 2;   // 16x16 px: компактно и читаемо в 1280x720
    const float lineStep = float(br::FontAtlas::textHeight(textScale)) + 8.0f;

    const std::string lvlVal = levelLabel.empty() ? title : levelLabel;
    const std::vector<std::string> metaLines = {
        "Уровень   : " + lvlVal,
        std::string("Сложность : ") + (difficult ? "HARD" : "NORM"),
        "Время     : " + fmtTime(elapsedSeconds),
    };

    int maxW = font.textWidth("Задание:", textScale);
    for (const std::string& m : metaLines)
        maxW = std::max(maxW, font.textWidth(m, textScale));
    for (const std::string& l : lines)
        maxW = std::max(maxW, font.textWidth(l, textScale));

    const float viewW = panelFrame().x;

    const float artW = gBriefingScreenTex ? 256.0f : 0.0f;
    const float artH = gBriefingScreenTex ? 192.0f : 0.0f;
    const float padX = 28.0f;
    const float padY = 20.0f;
    const float pw =
        std::max({460.0f, float(maxW) + padX * 2.0f, artW + padX * 2.0f});
    const float ph = padY * 2.0f +
                     (gBriefingScreenTex ? (artH + 12.0f) : 0.0f) +
                     float(metaLines.size()) * lineStep +
                     14.0f + lineStep +
                     float(lines.size()) * lineStep + 26.0f;
    const float px = std::max(16.0f, (viewW - pw) * 0.5f);
    const float py = (float(kHeight) - ph) * 0.5f;

    // Лёгкое затемнение игровой области (правая панель остаётся видимой).
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 165);
    const SDL_FRect full{0.0f, 0.0f, viewW, float(kHeight)};
    SDL_RenderFillRect(ren, &full);

    const SDL_FRect panel{px, py, pw, ph};
    SDL_SetRenderDrawColor(ren, 12, 14, 20, 242);
    SDL_RenderFillRect(ren, &panel);

    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &panel);
    const SDL_FRect inner{px + 3.0f, py + 3.0f, pw - 6.0f, ph - 6.0f};
    SDL_RenderRect(ren, &inner);

    float y = py + padY;
    if (gBriefingScreenTex) {
        const SDL_FRect artDst{px + (pw - artW) * 0.5f, y, artW, artH};
        SDL_RenderTexture(ren, gBriefingScreenTex, nullptr, &artDst);
        SDL_SetRenderDrawColor(ren, 225, 185, 60, 255);
        SDL_RenderRect(ren, &artDst);
        y += artH + 12.0f;
    }
    for (const std::string& m : metaLines) {
        font.draw(ren, px + padX, y, textScale, m,
                  SDL_Color{235, 235, 235, 255});
        y += lineStep;
    }

    y += 10.0f;
    const std::string hdr = "Задание:";
    const int hdrW = font.textWidth(hdr, textScale);
    font.draw(ren, px + (pw - float(hdrW)) * 0.5f, y, textScale, hdr,
              SDL_Color{255, 230, 60, 255});
    y += lineStep + 4.0f;

    for (const std::string& l : lines) {
        const int lw = font.textWidth(l, textScale);
        font.draw(ren, px + (pw - float(lw)) * 0.5f, y, textScale, l,
                  SDL_Color{255, 255, 255, 255});
        y += lineStep;
    }

    const std::string footer = "нажмите любую клавишу";
    const int fw = font.textWidth(footer, 1);
    font.draw(ren, px + (pw - float(fw)) * 0.5f, py + ph - 18.0f, 1, footer,
              SDL_Color{150, 150, 150, 255});
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}





namespace {

std::string primaryKeyName(const br::KeyBinding& b, const char* fallback) {
    if (b.keys.empty()) return fallback;
    if (b.keys.front() == SDL_SCANCODE_GRAVE) return "~";
    const char* name = SDL_GetScancodeName(b.keys.front());
    return (name && *name) ? std::string(name) : std::string(fallback);
}

std::string modName(SDL_Keymod mod) {
    if (mod & SDL_KMOD_CTRL) return "Ctrl";
    if (mod & SDL_KMOD_SHIFT) return "Shift";
    if (mod & SDL_KMOD_ALT) return "Alt";
    return "";
}

// Рисует пиксельную иконку мыши с подсветкой кнопки (0 — ЛКМ, 1 — ПКМ, 2 — СКМ, 3 — колесо).
void drawMouseIcon(SDL_Renderer* ren, float x, float y, int part) {
    // Корпус мыши 11x15 px
    const SDL_FRect body{x, y, 11.0f, 15.0f};
    SDL_SetRenderDrawColor(ren, 55, 60, 82, 255);
    SDL_RenderFillRect(ren, &body);

    // Левая кнопка
    const SDL_FRect lmb{x + 1.0f, y + 1.0f, 4.0f, 5.0f};
    if (part == 0) SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    else SDL_SetRenderDrawColor(ren, 85, 92, 120, 255);
    SDL_RenderFillRect(ren, &lmb);

    // Правая кнопка
    const SDL_FRect rmb{x + 6.0f, y + 1.0f, 4.0f, 5.0f};
    if (part == 1) SDL_SetRenderDrawColor(ren, 255, 130, 70, 255);
    else SDL_SetRenderDrawColor(ren, 85, 92, 120, 255);
    SDL_RenderFillRect(ren, &rmb);

    // Колёсико посередине
    const SDL_FRect wheel{x + 4.5f, y + 2.0f, 2.0f, 4.0f};
    if (part == 2 || part == 3) SDL_SetRenderDrawColor(ren, 110, 225, 255, 255);
    else SDL_SetRenderDrawColor(ren, 30, 34, 48, 255);
    SDL_RenderFillRect(ren, &wheel);

    // Разделитель и внешний контур
    SDL_SetRenderDrawColor(ren, 220, 185, 50, 255);
    SDL_RenderRect(ren, &body);
    SDL_RenderLine(ren, x + 1.0f, y + 6.5f, x + 9.0f, y + 6.5f);
}

// Рисует пиксельную крестовину из 4 клавиш со стрелками (15x15 px).
void drawArrowsIcon(SDL_Renderer* ren, float x, float y) {
    auto drawMiniCap = [&](float kx, float ky, int dir) {
        const SDL_FRect cap{kx, ky, 5.0f, 5.0f};
        SDL_SetRenderDrawColor(ren, 75, 82, 110, 255);
        SDL_RenderFillRect(ren, &cap);
        SDL_SetRenderDrawColor(ren, 220, 185, 50, 255);
        SDL_RenderRect(ren, &cap);
        // Стрелка-точка/штрих в центре мини-клавиши
        SDL_SetRenderDrawColor(ren, 255, 240, 145, 255);
        if (dir == 0) {
            // Вверх
            SDL_RenderPoint(ren, kx + 2.0f, ky + 1.0f);
            SDL_RenderLine(ren, kx + 1.0f, ky + 2.0f, kx + 3.0f, ky + 2.0f);
        } else if (dir == 1) {
            // Вниз
            SDL_RenderLine(ren, kx + 1.0f, ky + 2.0f, kx + 3.0f, ky + 2.0f);
            SDL_RenderPoint(ren, kx + 2.0f, ky + 3.0f);
        } else if (dir == 2) {
            // Влево
            SDL_RenderPoint(ren, kx + 1.0f, ky + 2.0f);
            SDL_RenderLine(ren, kx + 2.0f, ky + 1.0f, kx + 2.0f, ky + 3.0f);
        } else {
            // Вправо
            SDL_RenderLine(ren, kx + 2.0f, ky + 1.0f, kx + 2.0f, ky + 3.0f);
            SDL_RenderPoint(ren, kx + 3.0f, ky + 2.0f);
        }
    };
    drawMiniCap(x + 5.0f, y + 2.0f, 0);   // верх
    drawMiniCap(x + 5.0f, y + 8.0f, 1);   // низ
    drawMiniCap(x + 0.0f, y + 8.0f, 2);   // лево
    drawMiniCap(x + 10.0f, y + 8.0f, 3);  // право
}

// Возвращает ширину одного бейджа клавиши или кнопки мыши.
float keyBadgeWidth(br::FontAtlas& font, const std::string& k) {
    if (k.empty()) return 0.0f;
    const bool isMouse = (k == "ЛКМ" || k == "ПКМ" || k == "СКМ" || k == "Колесо");
    const bool isArrows = (k == "Стрелки");
    const float iconW = isMouse ? 14.0f : (isArrows ? 18.0f : 0.0f);
    const float padX = 6.0f;
    return float(font.textWidth(k, 1)) + padX * 2.0f + iconW;
}

// Рисует набор объёмных кейкапов и иконок мыши и возвращает общую ширину.
float drawKeyBadges(SDL_Renderer* ren, br::FontAtlas& font, float x, float y,
                    const std::vector<std::string>& keys) {
    const float padX = 6.0f;
    const float badgeH = 16.0f;
    const float gap = 5.0f;
    float curX = x;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const std::string& k = keys[i];
        if (k.empty()) continue;

        int mousePart = -1;
        if (k == "ЛКМ") mousePart = 0;
        else if (k == "ПКМ") mousePart = 1;
        else if (k == "СКМ") mousePart = 2;
        else if (k == "Колесо") mousePart = 3;

        const float bw = keyBadgeWidth(font, k);
        const float topY = y - 4.0f;

        // 1. Нижняя объёмная грань клавиши (3D-цоколь кейкапа)
        const SDL_FRect base{curX, topY + 2.0f, bw, badgeH};
        SDL_SetRenderDrawColor(ren, 22, 24, 34, 255);
        SDL_RenderFillRect(ren, &base);
        SDL_SetRenderDrawColor(ren, 150, 120, 35, 255);
        SDL_RenderRect(ren, &base);

        // 2. Верхняя крышка клавиши
        const SDL_FRect cap{curX, topY, bw, badgeH - 1.0f};
        SDL_SetRenderDrawColor(ren, 48, 53, 74, 255);
        SDL_RenderFillRect(ren, &cap);

        // 3. Светлый блик по верхнему и левому краю крышки
        SDL_SetRenderDrawColor(ren, 92, 102, 138, 255);
        SDL_RenderLine(ren, cap.x + 1.0f, cap.y + 1.0f,
                       cap.x + cap.w - 2.0f, cap.y + 1.0f);
        SDL_RenderLine(ren, cap.x + 1.0f, cap.y + 1.0f,
                       cap.x + 1.0f, cap.y + cap.h - 2.0f);

        // 4. Золотистая рамка крышки
        SDL_SetRenderDrawColor(ren, 235, 195, 65, 255);
        SDL_RenderRect(ren, &cap);

        // 5. Иконка мыши (если это кнопка мыши) + подпись клавиши
        float textX = curX + padX;
        if (mousePart >= 0) {
            drawMouseIcon(ren, curX + padX - 1.0f, topY, mousePart);
            textX += 14.0f;
        } else if (k == "Стрелки") {
            drawArrowsIcon(ren, curX + padX - 1.0f, topY);
            textX += 18.0f;
        }
        font.draw(ren, textX, y, 1, k, SDL_Color{255, 240, 145, 255});
        curX += bw + gap;
    }
    return curX - x;
}

}  // namespace

void drawHelpOverlay(SDL_Renderer* ren, br::FontAtlas& font,
                     const br::KeyConfig& keys) {
    auto mouseButtonLabel = [](Uint8 btn, const char* fallback) {
        if (btn == SDL_BUTTON_LEFT) return std::string("ЛКМ");
        if (btn == SDL_BUTTON_RIGHT) return std::string("ПКМ");
        if (btn == SDL_BUTTON_MIDDLE) return std::string("СКМ");
        return std::string(fallback);
    };
    const std::string btnSelect = mouseButtonLabel(keys.mouseSelect, "ЛКМ");
    const std::string btnOrder = mouseButtonLabel(keys.mouseOrder, "ПКМ");
    const std::string btnPan =
        mouseButtonLabel(Uint8(gUi.camera.panButton), "СКМ");

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 185);
    const SDL_FRect full{0.0f, 0.0f, float(kWidth), float(kHeight)};
    SDL_RenderFillRect(ren, &full);

    struct Row {
        std::vector<std::string> badges;
        std::string desc;
    };

    const std::string mod = modName(keys.groupModifier);
    std::vector<std::string> groupAssignBadges;
    if (!mod.empty()) groupAssignBadges.push_back(mod);
    groupAssignBadges.push_back("1..9, 0");

    const std::vector<Row> left = {
        {{btnSelect, "Рамка"}, "Выделить юнита / отряд"},
        {{"Shift", btnSelect}, "Добавить / убрать из отряда"},
        {{btnOrder}, "Приказ (идти / бой / добыча)"},
        {{"Ctrl", btnOrder}, "Задать путевые точки (маршрут)"},
        {{"Shift", btnSelect}, "Заказать сразу 5 юнитов"},
        {{btnOrder}, "Отменить последний заказ найма"},
        {{btnPan}, "Панорамирование камеры"},
        {{"Колесо", primaryKeyName(keys.zoomIn, "+"),
          primaryKeyName(keys.zoomOut, "-")}, "Масштаб (зум)"},
        {{primaryKeyName(keys.camUp, "W"), primaryKeyName(keys.camLeft, "A"),
          primaryKeyName(keys.camDown, "S"), primaryKeyName(keys.camRight, "D"),
          "Стрелки"}, "Прокрутка карты"},
    };
    const std::string cmdRange =
        primaryKeyName(keys.commandSlots[0], "R") + ".." +
        primaryKeyName(keys.commandSlots[5], "O");
    const std::vector<Row> right = {
        {groupAssignBadges, "Записать отряд в группу"},
        {{"1..9", "0"}, "Выбрать группу"},
        {{primaryKeyName(keys.stop, "X")}, "Остановить выделенных"},
        {{primaryKeyName(keys.harvestWood, "H"),
          primaryKeyName(keys.harvestMine, "G")}, "Отправить в лес / на шахту"},
        {{primaryKeyName(keys.build, "B")}, "Построить избу / амбар"},
        {{cmdRange}, "Кнопки панели команд (1..6)"},
        {{primaryKeyName(keys.researchScreen, "Tab")}, "Экран исследований"},
        {{primaryKeyName(keys.nextTrack, "M"),
          primaryKeyName(keys.musicStop, "N")}, "Следующий трек / стоп"},
        {{primaryKeyName(keys.saveGame, "F5"),
          primaryKeyName(keys.loadGame, "F6")}, "Сохранение / загрузка"},
        {{primaryKeyName(keys.quit, "Esc"),
          primaryKeyName(keys.briefing, "F2"),
          primaryKeyName(keys.debugMenu, "`"),
          primaryKeyName(keys.help, "F1")},
         "Пауза / задание / отладка / справка"},
    };

    auto calcColWidth = [&](const std::vector<Row>& rows, float& outBadgeColW) {
        outBadgeColW = 0.0f;
        float maxTotal = 0.0f;
        for (const Row& r : rows) {
            float bw = 0.0f;
            for (const std::string& b : r.badges)
                if (!b.empty()) bw += keyBadgeWidth(font, b) + 5.0f;
            if (bw > outBadgeColW) outBadgeColW = bw;
        }
        outBadgeColW += 6.0f;
        for (const Row& r : rows) {
            const float w = outBadgeColW + float(font.textWidth(r.desc, 1));
            if (w > maxTotal) maxTotal = w;
        }
        return maxTotal;
    };

    float leftBadgeW = 0.0f;
    float rightBadgeW = 0.0f;
    const float leftW = calcColWidth(left, leftBadgeW);
    const float rightW = calcColWidth(right, rightBadgeW);
    const float colGap = 24.0f;
    const float padSide = 18.0f;
    const float pw = std::max(float(kWidth) * 0.72f,
                              leftW + rightW + colGap + padSide * 2.0f);
    const float ph = 392.0f;
    const float px = (float(kWidth) - pw) * 0.5f;
    const float py = (float(kHeight) - ph) * 0.5f;
    const SDL_FRect panel{px, py, pw, ph};

    SDL_SetRenderDrawColor(ren, 24, 26, 36, 245);
    SDL_RenderFillRect(ren, &panel);
    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
    SDL_RenderRect(ren, &panel);

    const std::string title = "УПРАВЛЕНИЕ И ГОРЯЧИЕ КЛАВИШИ";
    const int tw = font.textWidth(title, 2);
    font.draw(ren, px + (pw - float(tw)) * 0.5f, py + 12.0f, 2, title,
              SDL_Color{255, 230, 60, 255});

    const float col1X = px + padSide;
    const float col2X = col1X + leftW + colGap;
    float y = py + 48.0f;

    font.draw(ren, col1X, y, 1, "Мышь и камера", SDL_Color{120, 200, 255, 255});
    font.draw(ren, col2X, y, 1, "Клавиатура", SDL_Color{120, 200, 255, 255});
    y += 20.0f;

    for (const Row& r : left) {
        drawKeyBadges(ren, font, col1X, y, r.badges);
        font.draw(ren, col1X + leftBadgeW, y, 1, r.desc,
                  SDL_Color{230, 230, 230, 255});
        y += 24.0f;
    }

    y = py + 68.0f;
    for (const Row& r : right) {
        drawKeyBadges(ren, font, col2X, y, r.badges);
        font.draw(ren, col2X + rightBadgeW, y, 1, r.desc,
                  SDL_Color{230, 230, 230, 255});
        y += 24.0f;
    }

    const std::string footer = primaryKeyName(keys.help, "F1") + ", " +
                               primaryKeyName(keys.quit, "Esc") +
                               " или клик — закрыть справку";
    const int fw = font.textWidth(footer, 1);
    font.draw(ren, px + (pw - float(fw)) * 0.5f, py + ph - 20.0f, 1, footer,
              SDL_Color{160, 160, 160, 255});
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}
