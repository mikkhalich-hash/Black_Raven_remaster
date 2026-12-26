// ui/hud_commands — сетка команд панели и подсказки.
#include "ui/hud.h"
#include "ui/hud_internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "core/level.h"
#include "core/tech.h"
#include "ui/ui_config.h"

namespace {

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
    if (kind == "guard") return CmdKind::Guard;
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
        case CmdKind::Guard: return "Охранять";
        case CmdKind::Deliver: return "Нести на склад";
        case CmdKind::DropCargo: return "Бросить груз";
        case CmdKind::Info:
            return b.infoKind == 1 ? "Население" : "Пища";
        default: return {};
    }
}

std::string mouseOrderLabel(const br::KeyConfig* keys) {
    if (!keys) return "ПКМ";
    if (keys->mouseOrder == SDL_BUTTON_LEFT) return "ЛКМ";
    if (keys->mouseOrder == SDL_BUTTON_MIDDLE) return "СКМ";
    return "ПКМ";
}

// Собирает первую строку подсказки: название и причину блокировки.
// Цена со значками ресурсов рисуется отдельной второй строкой.
std::string commandTooltip(const CmdButton& b, const br::KeyConfig* keys) {
    std::string title = b.name.empty() ? defaultCommandLabel(b) : b.name;
    if (title.empty()) return {};
    if (b.kind == CmdKind::Move)
        title += " (Shift+" + mouseOrderLabel(keys) + " — включить режим)";

    std::string result = title;
    if (!b.enabled && !b.disabledReason.empty())
        result += " (" + b.disabledReason + ")";
    std::string extra = b.damageText;
    if (!b.costText.empty()) {
        if (!extra.empty()) extra += ", ";
        extra += b.costText;
    }
    if (!extra.empty()) result += " — " + extra;
    return result;
}


// Есть ли здание, которое ограничено maxB2, но ещё требует более высокого
// уровня «Развития». Если таких нет, исследование в этой миссии бесполезно.
bool developmentHasEffect(const br::SimState& sim, const br::Content& content,
                          int side, int branch) {
    if (branch < 0) return false;
    const int current = br::researchLevel(sim, side, branch);
    for (const br::BuildingInfo& bi : content.rules.buildings) {
        const int need = br::requiredDevelopmentLevel(bi.key);
        if (need <= current) continue;
        if (!br::isBuildingAllowedByLevel(content.limits, side, bi.key))
            continue;
        return true;
    }
    return false;
}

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

// Кнопки для текущего выделения.
//
// Вход: sim; content; selection; selectedBuilding.
// Выход: до 12 кнопок в порядке показа.

std::vector<CmdButton> buildCommands(const br::SimState& sim,
                                     const br::Content& content,
                                     const std::vector<int>& selection,
                                     int selectedBuilding, int side,
                                     const br::FogState* fog,
                                     const UiContext& ctx) {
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

    auto addAction = [&](const br::MenuAction& a) {
        CmdButton b;
        b.kind = commandKind(a.kind);
        b.name = a.name;
        b.icon = a.icon;
        b.arg = a.arg;
        b.owner = side;

        int branch = -1;
        int branchLevel = 0;
        if (!a.branch.empty()) {
            branch = br::researchIndex(content.tech, a.branch);
            if (branch >= 0) branchLevel = br::researchLevel(sim, side, branch);
        }
        // Динамическая иконка: боевые attack/guard задают icon_base
        // (10/7/4 + уровень ветки), а кнопки исследования зданий —
        // базовую иконку ветки. У заклинаний юнита iconBase нет, их
        // фиксированные 45/46/47 сдвигать нельзя.
        if (branch >= 0) {
            if (a.iconBase >= 0) {
                b.icon = a.iconBase + branchLevel;
            } else if (a.kind == "research") {
                const int baseIcon = branchIcon(a.branch);
                if (baseIcon >= 0) {
                    // У лошади три исследования (уровни 1..3), но после
                    // третьего researchLevel == 3 нельзя прибавлять к 13:
                    // 16 — это уже иконка дороги. Максимум остаётся на
                    // третьей иконке лошади (15).
                    const int iconLevel =
                        (a.branch == "horse") ? std::min(branchLevel, 2)
                                              : branchLevel;
                    b.icon = baseIcon + iconLevel;
                }
            }
        }

        // hTOWER/kTOWER: в крепости доступны только первые N слотов найма.
        // В HUD сторона — это сторона меню; limitsIndexForSide оставляет
        // индексацию игрока прежней (свой блок).
        if (b.kind == CmdKind::Hire &&
            !br::isUnitAllowedByFortCap(
                content.limits, br::limitsIndexForSide(side, sim.playerSide),
                a.arg)) {
            out.push_back(CmdButton{});
            return;
        }

        const bool reqOk =
            a.requiredBuilding.empty() ||
            br::hasReadyBuildingKey(sim, content, side, a.requiredBuilding);
        // Для найма сохраняем фиксированный слот с иконкой и причиной блокировки
        // (заполнится в ветке CmdKind::Hire ниже); остальные команды скрываем.
        if (!reqOk) {
            if (b.kind == CmdKind::Page)
                out.push_back(CmdButton{});
            if (b.kind != CmdKind::Hire) return;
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
                if (u && u->alive && br::isCarryingCargo(*u)) {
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
            // В меню юнита показываем только изученные заклинания, которые
            // вообще можно было изучить в этой миссии. Недоступные и ещё
            // не изученные кнопки не занимают слоты.
            if (branch < 0 || branchLevel < a.minLevel) return;
            if (a.minLevel >
                br::researchCap(content.tech, content.limits, side, a.branch))
                return;
            const br::SpellDef* sd = content.spells.find(a.arg);
            if (!sd) {
                b.enabled = false;
                out.push_back(b);
                return;
            }
            if (b.name.empty()) b.name = sd->name;
            if (sd->effect == br::SpellEffect::Heal) {
                b.costText = std::to_string(sd->healCostPerHp) +
                             " маны за 1 HP (до " +
                             std::to_string(sd->healMax) + " HP)";
            } else if (sd->effect == br::SpellEffect::Raise) {
                const int perSkeleton =
                    sd->manaPerSkeleton > 0 ? sd->manaPerSkeleton : sd->mana;
                b.costText =
                    std::to_string(perSkeleton) + " маны за скелета";
            } else {
                b.costText = "мана: " + std::to_string(sd->mana);
            }
            if (a.arg == 16)
                b.hintText = "двойной щелчок — автолечение вкл/выкл";
            else if (a.arg == 19)
                b.hintText = "двойной щелчок — автоподъём вкл/выкл";
            if (sd->effect == br::SpellEffect::Rain) {
                const int drops = sd->dropCount > 0 ? sd->dropCount : 4;
                const int dmg = sd->damage > 0 ? sd->damage : 30;
                const int dmgMax =
                    dmg + std::max(0, sd->damageRandom);
                b.hintText = "урон по площади: " +
                             std::to_string(drops * dmg) + "–" +
                             std::to_string(drops * dmgMax) + " (" +
                             std::to_string(drops) + " капли × " +
                             std::to_string(dmg) + "–" +
                             std::to_string(dmgMax) +
                             "; если все попадут)";
            } else if (sd->effect == br::SpellEffect::Tornado) {
                const int period = sd->period > 0 ? sd->period : 3;
                const int ticksMin = sd->ticks > 0 ? sd->ticks : 64;
                const int ticksMax = ticksMin + 63;
                const int hitsMin = ticksMin / period;
                const int hitsMax = ticksMax / period;
                const int dmg = sd->damage > 0 ? sd->damage : 15;
                const int dmgMax =
                    dmg + std::max(0, sd->damageRandom);
                b.hintText = "урон по площади: " +
                             std::to_string(dmg * hitsMin) + "–" +
                             std::to_string(dmgMax * hitsMax) + " (" +
                             std::to_string(dmg) + " × " +
                             std::to_string(hitsMin) + "–" +
                             std::to_string(hitsMax) +
                             " удара; если цель остаётся в клетке)";
            } else if (sd->effect == br::SpellEffect::Aura) {
                const int duration =
                    sd->duration > 0 ? sd->duration : 150;
                const int dmg = sd->auraDamage > 0 ? sd->auraDamage : 5;
                const int radius = sd->auraRadius > 0 ? sd->auraRadius : 1;
                const int cells = (2 * radius + 1) * (2 * radius + 1) - 1;
                const int perTarget = dmg * duration;
                b.hintText = "урон по площади: " +
                             std::to_string(perTarget) +
                             " одной цели, до " +
                             std::to_string(perTarget * cells) + " по " +
                             std::to_string(cells) + " клеткам (" +
                             std::to_string(dmg) + " × " +
                             std::to_string(duration) +
                             " тиков; включая союзников)";
            }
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
            if (const br::BuildingInfo* biPtr =
                    content.rules.buildingByKey(a.key)) {
                const br::BuildingInfo& bi = *biPtr;

                // hmaxB1/hmaxB2 задают, сколько стандартных/продвинутых
                // зданий доступно в меню стройки.
                if (!br::isBuildingAllowedByLevel(content.limits, side, bi.key))
                    return;

                const int needDev = br::requiredDevelopmentLevel(bi.key);
                if (needDev > 0) {
                    const int devIdx =
                        br::researchIndex(content.tech, "development");
                    if (devIdx >= 0 &&
                        br::researchLevel(sim, side, devIdx) < needDev) {
                        b.enabled = false;
                        b.disabledReason =
                            "не изучено (развитие ур. " +
                            std::to_string(needDev) + ")";
                    }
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
            const std::string missing =
                br::missingUnitRequirement(sim, content, side, a.arg);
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
            const int cap = br::researchCap(content.tech, content.limits,
                                            side, a.key);
            if (a.key == "development" &&
                !developmentHasEffect(sim, content, side, branch)) {
                b.arg = branch;
                b.researchLevel = target;
                b.enabled = false;
                b.disabledReason =
                    "в этой миссии развитие ничего не открывает";
                out.push_back(b);
                return;
            }
            const br::TechStep step =
                br::techLevelFor(content.tech, a.key, target);
            // Кнопки конкретных заклинаний церкви/башни (level 1..3):
            // недоступные по лимиту миссии и уже изученные не показываем.
            if (a.level > 0 &&
                (target > cap || target <= current || step.level != target ||
                 step.time <= 0))
                return;
            b.arg = branch;
            b.researchLevel = target;
            b.money = step.cost;
            const bool levelExists =
                target >= 1 && target <= cap && step.level == target &&
                step.time > 0;
            b.enabled = reqOk && techOk && levelExists &&
                        target == current + 1;
            if (!b.enabled) {
                if (!techOk) {
                    b.disabledReason = "не изучено";
                } else if (current >= cap) {
                    b.disabledReason = "ветка изучена полностью";
                } else if (target > cap) {
                    b.disabledReason = "недоступно в этой миссии";
                } else if (!levelExists) {
                    b.disabledReason = "ветка изучена полностью";
                } else if (current >= target) {
                    b.disabledReason = "изучено";
                } else if (target != current + 1) {
                    b.disabledReason = "сначала предыдущий уровень";
                }
            }
            // Сторона вне 0..1 (наблюдатель, значение из миссии или сейва)
            // не должна читать таймеры чужой стороны — раньше (side & 1)
            // молча подменял сторону.
            if (side == 0 || side == 1) {
                const std::size_t rIdx = std::size_t(side * 7 + branch);
                if (b.enabled && rIdx < sim.researchTicks.size() &&
                    sim.researchTicks[rIdx] > 0 && target == current + 1 &&
                    step.time > 0) {
                    b.enabled = false;
                    b.disabledReason = "идёт исследование";
                    b.progress = std::clamp(
                        1.0f - float(sim.researchTicks[rIdx]) / float(step.time),
                        0.0f, 1.0f);
                }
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
        if (b.kind == CmdKind::Attack) {
            std::vector<int> damages;
            bool anyMage = false;
            bool anyCatapult = false;
            for (int id : selection) {
                const br::UnitState* u = sim.findUnit(id);
                if (!u || !u->alive || u->owner != side) continue;
                const br::UnitStats* ust = content.rules.unit(u->type);
                if (!ust || ust->attackType == "none") continue;
                const auto menuIt = content.unitMenu.byType.find(u->type);
                if (menuIt == content.unitMenu.byType.end()) continue;
                bool hasAttack = false;
                for (const br::MenuAction& act : menuIt->second.main)
                    if (act.kind == "attack") {
                        hasAttack = true;
                        break;
                    }
                if (!hasAttack) continue;
                const int dmg = ust->attackType == "melee"
                                    ? br::effectiveForce(sim, content, *u)
                                    : br::effectiveShot(sim, content, *u);
                if (dmg > 0) {
                    damages.push_back(dmg);
                    if (ust->attackProjectile == 6) anyCatapult = true;
                }
                if (ust->attackType == "spell") anyMage = true;
            }
            if (!damages.empty()) {
                const auto range =
                    std::minmax_element(damages.begin(), damages.end());
                std::string text = std::to_string(*range.first);
                if (*range.second != *range.first)
                    text += "–" + std::to_string(*range.second);
                if (anyCatapult) text += " (в центре ×3)";
                b.damageText = "урон: " + text;
            }
            if (anyMage) b.costText = "мана: 3 за выстрел";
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
        if (!bstate || !bstate->alive) return out;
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
        // Во время производства или приостановленной очереди «Отмена»
        // должна оставаться в шестом слоте.
        if (bstate->produceType >= 0 || !bstate->queue.empty()) {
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
        const bool sideOk = (side == 0 || side == 1);
        for (const CmdButton& cb : out) {
            if (cb.kind != CmdKind::Research) continue;
            if (!sideOk || cb.arg < 0 || cb.arg > 6) continue;
            const std::size_t rIdx = std::size_t(side * 7 + cb.arg);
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
    if (ctx.cmdPage != 0) {
        const auto page = it->second.pages.find(ctx.cmdPage);
        if (page != it->second.pages.end()) actions = &page->second;
    }
    for (const br::MenuAction& a : *actions) addAction(a);

    bool anyMoveOnly = false;
    bool anyHold = false;
    bool anyGuard = false;
    for (int id : selection) {
        const br::UnitState* u = sim.findUnit(id);
        if (!u || !u->alive || u->owner != side) continue;
        if (u->stance == br::UnitStance::MoveOnly) anyMoveOnly = true;
        if (u->stance == br::UnitStance::Hold) anyHold = true;
        if (u->stance == br::UnitStance::Guard) anyGuard = true;
    }
    for (CmdButton& cb : out) {
        if (cb.kind == CmdKind::Move && anyMoveOnly) cb.active = true;
        if (cb.kind == CmdKind::Hold && anyHold) cb.active = true;
        if (cb.kind == CmdKind::Guard && anyGuard) cb.active = true;
    }
    return out;
}

// Ждёт ли кнопка клика по карте: её режим приказа уже выбран.
//
// Вход: button. Выход: true, если ctx.pending* соответствует этой кнопке.
bool commandAwaitsTarget(const CmdButton& button, const UiContext& ctx) {
    if (button.active) return true;
    switch (button.kind) {
        case CmdKind::Move: return ctx.pendingOrder == 1;
        case CmdKind::Attack: return ctx.pendingOrder == 2;
        case CmdKind::Repair: return ctx.pendingOrder == 3;
        case CmdKind::Path: return ctx.pendingPath;
        case CmdKind::Wall: return ctx.pendingWall;
        case CmdKind::Spell: return ctx.pendingSpell == button.arg;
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
                                    int playerWood, HudState& hud,
                                    const UiContext& ctx,
                                    const br::KeyConfig* keys) {
    std::vector<SDL_FRect> rects;
    // Клетки сетки в координатах спрайта панели — из ui.json (unit_buttons
    // или building_buttons).
    const std::array<int, 2>& cellX = grid.x;
    const std::array<int, 3>& cellY = grid.y;
    const float cellSize = float(grid.size);

    // Курсор в координатах рендерера: SDL_GetMouseState отдаёт оконные
    // координаты, их надо перевести с учётом масштаба и вьюпорта. Если
    // курсор вне окна, наведение не считаем — иначе кнопка «залипнет».
    float mx = 0.0f;
    float my = 0.0f;
    SDL_MouseButtonFlags mouseButtons = 0;
    const bool mouseOverWindow =
        br::ui::getMouseRenderCoords(ren, mx, my, &mouseButtons);
    const bool lmbDown = (mouseButtons & SDL_BUTTON_LMASK) != 0;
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

        auto drawInfoRow = [&](int rowIdx, int btnIdx) {
            if (btnIdx < 0) return;
            const std::string& line = buttons[std::size_t(btnIdx)].name;
            const float boxY = py0 + float(cellY[rowIdx]) * s;
            const SDL_FRect box{boxX, boxY, boxW, boxH};

            // Единая полноширинная плашка без обрезки и перегородки.
            SDL_SetRenderDrawColor(ren, 255, 255, 165, 255);
            SDL_RenderFillRect(ren, &box);
            SDL_SetRenderDrawColor(ren, 20, 18, 12, 255);
            SDL_RenderRect(ren, &box);

            // Пиксельные уголки в стиле оригинальных рамок.
            const float px = std::max(2.0f, s);
            const SDL_FRect tl1{boxX + px, boxY + px, px * 2.0f, px};
            const SDL_FRect tl2{boxX + px, boxY + px * 2.0f, px, px};
            const SDL_FRect br1{boxX + boxW - px * 3.0f,
                                boxY + boxH - px * 2.0f, px * 2.0f, px};
            const SDL_FRect br2{boxX + boxW - px * 2.0f,
                                boxY + boxH - px * 3.0f, px, px};
            SDL_RenderFillRect(ren, &tl1);
            SDL_RenderFillRect(ren, &tl2);
            SDL_RenderFillRect(ren, &br1);
            SDL_RenderFillRect(ren, &br2);

            int textScale = 2;
            const float padLeft = 8.0f;
            if (float(font.textWidth(line, textScale)) > boxW - padLeft * 2.0f)
                textScale = 1;
            const float th = float(br::FontAtlas::textHeight(textScale));
            font.draw(ren, boxX + padLeft,
                      boxY + (boxH - th) * 0.5f, textScale, line,
                      SDL_Color{15, 15, 15, 255});
        };

        drawInfoRow(0, foodIdx);
        drawInfoRow(1, peopleIdx);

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
            (buttons[i].active || commandAwaitsTarget(buttons[i], ctx));
        const bool pressed = (hovered && lmbDown && !ctx.boxActive) || active;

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

        if (buttons[i].kind == CmdKind::Guard && buttons[i].icon < 0) {
            // «Охранять»: кольцо с точкой в центре. Рисуем процедурно,
            // чтобы не заводить отдельный кадр в PNG-листе.
            SDL_SetRenderDrawColor(ren, modR, modG, modB, 255);
            const float cx = iconRect.x + iconRect.w * 0.5f;
            const float cy = iconRect.y + iconRect.h * 0.5f;
            const float rad = std::min(iconRect.w, iconRect.h) * 0.30f;
            constexpr int kSegments = 20;
            for (int s = 0; s < kSegments; ++s) {
                const float a0 =
                    6.2831853f * float(s) / float(kSegments);
                const float a1 =
                    6.2831853f * float(s + 1) / float(kSegments);
                SDL_RenderLine(ren, cx + std::cos(a0) * rad,
                               cy + std::sin(a0) * rad,
                               cx + std::cos(a1) * rad,
                               cy + std::sin(a1) * rad);
            }
            const SDL_FRect dot{cx - 1.5f, cy - 1.5f, 3.0f, 3.0f};
            SDL_RenderFillRect(ren, &dot);
        } else if ((hud.btnSheet || hud.btnSheetOrc) &&
                   buttons[i].icon >= 0) {
            // Пиктограмма из листа: индекс = row * columns + col. У кунгов
            // свой лист (в частности, свой щит).
            SDL_Texture* sheet =
                (buttons[i].owner == 1 && hud.btnSheetOrc)
                    ? hud.btnSheetOrc
                    : hud.btnSheet;
            if (!sheet) sheet = hud.btnSheetOrc;
            const int cell = gUi.panel.buttonSprite;
            const int cols = gUi.panel.buttonColumns;
            const SDL_FRect src{float((buttons[i].icon % cols) * cell),
                                float((buttons[i].icon / cols) * cell),
                                float(cell), float(cell)};
            SDL_SetTextureColorMod(sheet, modR, modG, modB);
            SDL_RenderTexture(ren, sheet, &src, &iconRect);
            SDL_SetTextureColorMod(sheet, 255, 255, 255);
        } else if (buttons[i].tile > 0 && atlas.texture()) {
            const SDL_FRect src = atlas.srcRect(buttons[i].tile);
            SDL_SetTextureColorMod(atlas.texture(), modR, modG, modB);
            SDL_RenderTexture(ren, atlas.texture(), &src, &iconRect);
            SDL_SetTextureColorMod(atlas.texture(), 255, 255, 255);
        } else if (buttons[i].unitType >= 0 &&
                   units.texture(buttons[i].owner)) {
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
            // Бейдж задаётся в единицах панели, а не экрана: при s=3
            // сохраняем прежний размер, при s=2 уменьшаем вместе с кнопкой.
            // Иначе при смене масштаба интерфейса цифра выглядит
            // непропорционально большой.
            const float panelFactor = s / 3.0f;
            const int textScale = SDL_max(
                1, int(std::lround(float(SDL_max(1, qb.scale)) *
                                   panelFactor)));
            const int tw = font.textWidth(count, textScale);
            const int th = br::FontAtlas::textHeight(textScale);
            const float ox = float(qb.offsetX) * panelFactor;
            const float oy = float(qb.offsetY) * panelFactor;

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
        if (commandAwaitsTarget(buttons[i], ctx)) {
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
        const std::string tip = commandTooltip(hb, keys);
        if (!tip.empty()) {
            const SDL_FRect& btn = rects[std::size_t(hoveredIndex)];
            const float padX = 6.0f;
            const float padY = 4.0f;
            const float lineH = float(br::FontAtlas::textHeight(1));
            const float titleW = float(font.textWidth(tip, 1));
            const bool hasHint = !hb.hintText.empty();
            const float hintW =
                hasHint ? float(font.textWidth(hb.hintText, 1)) : 0.0f;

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

            const float contentW =
                std::max(titleW, std::max(costRowW, hintW));
            const float costRowH = hasCost ? std::max(lineH, iconSz) : 0.0f;
            const float boxW = contentW + padX * 2.0f;
            const float boxH = padY * 2.0f + lineH +
                               (hasCost ? (rowGap + costRowH) : 0.0f) +
                               (hasHint ? (rowGap + lineH) : 0.0f);

            // Панель прижата вправо, поэтому ставим подсказку слева от
            // кнопки и зажимаем в границах экрана.
            float bx = btn.x - boxW - 6.0f;
            float by = btn.y + (btn.h - boxH) * 0.5f;
            bx = SDL_clamp(bx, 4.0f, float(ctx.viewW) - boxW - 4.0f);
            by = SDL_clamp(by, 4.0f, float(ctx.viewH) - boxH - 4.0f);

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
            if (hasHint) {
                const float hintY = by + padY + lineH + rowGap +
                                    (hasCost ? (rowGap + costRowH) : 0.0f);
                font.draw(ren, bx + padX, hintY, 1, hb.hintText, textColor);
            }

            if (hasCost) {
                float cx = bx + padX;
                const float rowY = by + padY + lineH + rowGap;
                const float iconY = rowY + (costRowH - iconSz) * 0.5f;
                const float textY = rowY + (costRowH - lineH) * 0.5f;

                if (hb.money > 0) {
                    if (hud.resTilesTex) {
                        const SDL_FRect srcGold{float(rb.goldSrcX), 0.0f,
                                                float(rb.srcSize),
                                                float(rb.srcSize)};
                        const SDL_FRect dstGold{cx, iconY, iconSz, iconSz};
                        SDL_RenderTexture(ren, hud.resTilesTex, &srcGold, &dstGold);
                    }
                    cx += iconSz + iconGap;
                    const SDL_Color gCol = (playerGold >= hb.money)
                                               ? gUi.colors.gold
                                               : SDL_Color{255, 110, 110, 255};
                    font.draw(ren, cx, textY, 1, goldStr, gCol);
                    cx += float(font.textWidth(goldStr, 1)) + pairGap;
                }

                if (hb.wood > 0) {
                    if (hud.resTilesTex) {
                        const SDL_FRect srcWood{float(rb.woodSrcX), 0.0f,
                                                float(rb.srcSize),
                                                float(rb.srcSize)};
                        const SDL_FRect dstWood{cx, iconY, iconSz, iconSz};
                        SDL_RenderTexture(ren, hud.resTilesTex, &srcWood, &dstWood);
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
