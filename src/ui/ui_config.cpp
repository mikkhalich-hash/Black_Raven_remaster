// ui/ui_config — настройки интерфейса: реализация.
//
// Подробное описание — в ui/ui_config.h.
//
// Зависимости: core/json.h.
#include "ui/ui_config.h"

#include <utility>

#include "core/json.h"
#include "ui/hud.h"

UiConfig gUi;

int kWidth = 1280;
int kHeight = 720;

namespace {

// Читает целое поле объекта.
int fieldInt(const br::json::Value& obj, const char* key, int fallback) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

// Читает строку.
std::string fieldStr(const br::json::Value& obj, const char* key,
                     const std::string& fallback) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asString() : fallback;
}

// Читает прямоугольник {x,y,w,h}.
UiRect fieldRect(const br::json::Value& obj, const char* key, UiRect fallback) {
    const br::json::Value* v = obj.find(key);
    if (!v || !v->isObject()) return fallback;
    UiRect r;
    r.x = fieldInt(*v, "x", fallback.x);
    r.y = fieldInt(*v, "y", fallback.y);
    r.w = fieldInt(*v, "w", fallback.w);
    r.h = fieldInt(*v, "h", fallback.h);
    r.spriteDy = fieldInt(*v, "sprite_dy", fallback.spriteDy);
    return r;
}

// Читает цвет [r,g,b] (альфа 255).
SDL_Color fieldColor(const br::json::Value& obj, const char* key, SDL_Color fallback) {
    const br::json::Value* v = obj.find(key);
    if (!v || !v->isArray()) return fallback;
    const auto& items = v->items();
    if (items.size() < 3) return fallback;
    SDL_Color c;
    c.r = Uint8(items[0].asInt(fallback.r));
    c.g = Uint8(items[1].asInt(fallback.g));
    c.b = Uint8(items[2].asInt(fallback.b));
    c.a = 255;
    return c;
}

}  // namespace

SDL_FRect MinimapLayoutConfig::rectFor(int windowWidth, int windowHeight) const {
    if (anchor == "panel_top") {
        const PanelFrame pf = panelFrame(windowWidth, windowHeight);
        return SDL_FRect{
            pf.x + float(x) * pf.scale,
            pf.y + float(y) * pf.scale,
            float(width) * pf.scale,
            float(height) * pf.scale};
    }
    const bool right = anchor.find("right") != std::string::npos;
    const bool bottom = anchor.find("bottom") != std::string::npos;
    const float left = right ? float(windowWidth - x - width) : float(x);
    const float top = bottom ? float(windowHeight - y - height) : float(y);
    return SDL_FRect{left, top, float(width), float(height)};
}

std::string loadUi(const std::string& path, UiConfig& out,
                   const br::AssetManifest* manifest) {
    br::json::Value root;
    std::string err;
    if (!br::json::parseFile(path, root, err)) return err;
    if (!root.isObject()) return path + ": ожидался объект верхнего уровня";

    if (const br::json::Value* w = root.find("window")) {
        if (w->isObject()) {
            out.windowWidth = fieldInt(*w, "width", out.windowWidth);
            out.windowHeight = fieldInt(*w, "height", out.windowHeight);
            out.title = fieldStr(*w, "title", out.title);
        }
    }
    if (const br::json::Value* f = root.find("font")) {
        if (f->isObject()) out.fontPath = fieldStr(*f, "path", out.fontPath);
    }
    if (const br::json::Value* p = root.find("panel")) {
        if (p->isObject()) {
            UiPanel& panel = out.panel;
            panel.sprite = fieldStr(*p, "sprite", panel.sprite);
            panel.buttonsSheet =
                fieldStr(*p, "buttons_sheet", panel.buttonsSheet);
            panel.spriteWidth = fieldInt(*p, "sprite_width", panel.spriteWidth);
            panel.spriteHeight = fieldInt(*p, "sprite_height", panel.spriteHeight);
            // Старый блок buttons задаёт обе сетки как значения по умолчанию.
            panel.unitButtons.size = fieldInt(*p, "buttons_size", panel.unitButtons.size);
            panel.buildingButtons.size = panel.unitButtons.size;
            if (const br::json::Value* b = p->find("buttons")) {
                if (b->isObject()) {
                    panel.buttonSprite = fieldInt(*b, "sprite", panel.buttonSprite);
                    panel.buttonColumns = fieldInt(*b, "columns", panel.buttonColumns);
                    if (const br::json::Value* xs = b->find("x")) {
                        if (xs->isArray() && xs->items().size() >= 2) {
                            for (int i = 0; i < 2; ++i) {
                                panel.unitButtons.x[i] =
                                    xs->items()[i].asInt(panel.unitButtons.x[i]);
                                panel.buildingButtons.x[i] = panel.unitButtons.x[i];
                            }
                        }
                    }
                    if (const br::json::Value* ys = b->find("y")) {
                        if (ys->isArray() && ys->items().size() >= 3) {
                            for (int i = 0; i < 3; ++i) {
                                panel.unitButtons.y[i] =
                                    ys->items()[i].asInt(panel.unitButtons.y[i]);
                                panel.buildingButtons.y[i] = panel.unitButtons.y[i];
                            }
                        }
                    }
                    panel.unitButtons.size = fieldInt(*b, "size", panel.unitButtons.size);
                    panel.buildingButtons.size = panel.unitButtons.size;
                }
            }
            if (const br::json::Value* li = p->find("level_icons")) {
                if (li->isObject()) {
                    out.panel.levelIcons.x = fieldInt(*li, "x", out.panel.levelIcons.x);
                    out.panel.levelIcons.y = fieldInt(*li, "y", out.panel.levelIcons.y);
                    out.panel.levelIcons.size = fieldInt(*li, "size", out.panel.levelIcons.size);
                    out.panel.levelIcons.gap = fieldInt(*li, "gap", out.panel.levelIcons.gap);
                }
            }
            // Отдельные сетки: меню юнита и меню здания.
            auto readGrid = [](const br::json::Value& obj, UiButtonGrid& g) {
                if (const br::json::Value* xs = obj.find("x")) {
                    if (xs->isArray() && xs->items().size() >= 2)
                        for (int i = 0; i < 2; ++i)
                            g.x[i] = xs->items()[i].asInt(g.x[i]);
                }
                if (const br::json::Value* ys = obj.find("y")) {
                    if (ys->isArray() && ys->items().size() >= 3)
                        for (int i = 0; i < 3; ++i)
                            g.y[i] = ys->items()[i].asInt(g.y[i]);
                }
                g.size = fieldInt(obj, "size", g.size);
            };
            if (const br::json::Value* ub = p->find("unit_buttons")) {
                if (ub->isObject()) readGrid(*ub, out.panel.unitButtons);
            }
            if (const br::json::Value* bb = p->find("building_buttons")) {
                if (bb->isObject()) readGrid(*bb, out.panel.buildingButtons);
            }
            if (const br::json::Value* qb = p->find("queue_badge")) {
                if (qb->isObject()) {
                    out.panel.queueBadge.scale =
                        SDL_max(1, fieldInt(*qb, "scale", out.panel.queueBadge.scale));
                    out.panel.queueBadge.offsetX =
                        fieldInt(*qb, "offset_x", out.panel.queueBadge.offsetX);
                    out.panel.queueBadge.offsetY =
                        fieldInt(*qb, "offset_y", out.panel.queueBadge.offsetY);
                    out.panel.queueBadge.align =
                        fieldStr(*qb, "align", out.panel.queueBadge.align);
                }
            }
            if (const br::json::Value* wl = p->find("wbar_leds")) {
                if (wl->isObject()) {
                    out.panel.wbarLeds.x =
                        fieldInt(*wl, "x", out.panel.wbarLeds.x);
                    out.panel.wbarLeds.y =
                        fieldInt(*wl, "y", out.panel.wbarLeds.y);
                    out.panel.wbarLeds.cellW =
                        fieldInt(*wl, "cell_w", out.panel.wbarLeds.cellW);
                    out.panel.wbarLeds.cellH =
                        fieldInt(*wl, "cell_h", out.panel.wbarLeds.cellH);
                    out.panel.wbarLeds.gapX =
                        fieldInt(*wl, "gap_x", out.panel.wbarLeds.gapX);
                    out.panel.wbarLeds.gapY =
                        fieldInt(*wl, "gap_y", out.panel.wbarLeds.gapY);
                    out.panel.wbarLeds.cols =
                        fieldInt(*wl, "cols", out.panel.wbarLeds.cols);
                    out.panel.wbarLeds.rows =
                        fieldInt(*wl, "rows", out.panel.wbarLeds.rows);
                }
            }
            if (const br::json::Value* rb = p->find("resources_bar")) {
                if (rb->isObject()) {
                    UiResourcesBar& r = out.panel.resourcesBar;
                    r.enabled =
                        fieldInt(*rb, "enabled", r.enabled ? 1 : 0) != 0;
                    r.sprite = fieldStr(*rb, "sprite", r.sprite);
                    r.srcSize = SDL_max(1, fieldInt(*rb, "src_size", r.srcSize));
                    r.woodSrcX = fieldInt(*rb, "wood_src_x", r.woodSrcX);
                    r.goldSrcX = fieldInt(*rb, "gold_src_x", r.goldSrcX);
                    r.iconSize =
                        SDL_max(8, fieldInt(*rb, "icon_size", r.iconSize));
                    r.offsetFromPanel = fieldInt(*rb, "offset_from_panel",
                                                 r.offsetFromPanel);
                    r.y = fieldInt(*rb, "y", r.y);
                    r.textScale =
                        SDL_max(1, fieldInt(*rb, "text_scale", r.textScale));
                    if (const br::json::Value* pz = rb->find("pad_zeros"))
                        r.padZeros = pz->asBool(r.padZeros);
                }
            }
            panel.portrait = fieldRect(*p, "portrait", panel.portrait);
            panel.healthBar = fieldRect(*p, "health_bar", panel.healthBar);
            panel.manaBar = fieldRect(*p, "mana_bar", panel.manaBar);
            if (const br::json::Value* g = p->find("gold_text")) {
                if (g->isObject()) {
                    panel.goldText[0] = fieldInt(*g, "x", panel.goldText[0]);
                    panel.goldText[1] = fieldInt(*g, "y", panel.goldText[1]);
                }
            }
            if (const br::json::Value* wd = p->find("wood_text")) {
                if (wd->isObject()) {
                    panel.woodText[0] = fieldInt(*wd, "x", panel.woodText[0]);
                    panel.woodText[1] = fieldInt(*wd, "y", panel.woodText[1]);
                }
            }
            if (const br::json::Value* nm = p->find("name_text")) {
                if (nm->isObject()) {
                    panel.nameText[0] = fieldInt(*nm, "x", panel.nameText[0]);
                    panel.nameText[1] = fieldInt(*nm, "y", panel.nameText[1]);
                }
            }
        }
    }
    if (const br::json::Value* b = root.find("bottom")) {
        if (b->isObject()) {
            out.bottom.height = fieldInt(*b, "height", out.bottom.height);
            out.bottom.textX = fieldInt(*b, "text_x", out.bottom.textX);
            if (const br::json::Value* v = b->find("building_x"))
                out.bottom.buildingX = float(v->asNumber(out.bottom.buildingX));
            if (const br::json::Value* q = b->find("queue")) {
                if (q->isObject()) {
                    if (const br::json::Value* v = q->find("x"))
                        out.bottom.queueX =
                            float(v->asNumber(out.bottom.queueX));
                    out.bottom.queueY =
                        fieldInt(*q, "y", out.bottom.queueY);
                    out.bottom.queueSize =
                        fieldInt(*q, "size", out.bottom.queueSize);
                    out.bottom.queueGap =
                        fieldInt(*q, "gap", out.bottom.queueGap);
                }
            }
            if (const br::json::Value* sq = b->find("squad")) {
                if (sq->isObject()) {
                    out.bottom.squadX = fieldInt(*sq, "x", out.bottom.squadX);
                    out.bottom.squadY = fieldInt(*sq, "y", out.bottom.squadY);
                    out.bottom.squadSize =
                        fieldInt(*sq, "size", out.bottom.squadSize);
                    out.bottom.squadGap =
                        fieldInt(*sq, "gap", out.bottom.squadGap);
                    out.bottom.hpY = fieldInt(*sq, "hp_y", out.bottom.hpY);
                    out.bottom.hpH = fieldInt(*sq, "hp_h", out.bottom.hpH);
                }
            }
        }
    }
    if (const br::json::Value* c = root.find("colors")) {
        if (c->isObject()) {
            out.colors.gold = fieldColor(*c, "gold", out.colors.gold);
            out.colors.wood = fieldColor(*c, "wood", out.colors.wood);
            out.colors.health = fieldColor(*c, "health", out.colors.health);
            out.colors.mana = fieldColor(*c, "mana", out.colors.mana);
        }
    }
    if (const br::json::Value* cam = root.find("camera")) {
        if (cam->isObject()) {
            out.camera.edgeScroll = fieldInt(*cam, "edge_scroll",
                                             out.camera.edgeScroll ? 1 : 0) != 0;
            out.camera.edgeMargin = fieldInt(*cam, "edge_margin", out.camera.edgeMargin);
            if (const br::json::Value* v = cam->find("edge_speed"))
                out.camera.edgeSpeed = float(v->asNumber(out.camera.edgeSpeed));
            out.camera.panButton = fieldInt(*cam, "pan_button", out.camera.panButton);
            out.camera.zoomMin = fieldInt(*cam, "zoom_min", out.camera.zoomMin);
            out.camera.zoomMax = fieldInt(*cam, "zoom_max", out.camera.zoomMax);
            if (const br::json::Value* v = cam->find("zoom_step"))
                out.camera.zoomStep = float(v->asNumber(out.camera.zoomStep));
        }
    }
    if (const br::json::Value* mm = root.find("minimap")) {
        if (mm->isObject()) {
            MinimapLayoutConfig& m = out.minimap;
            m.enabled = fieldInt(*mm, "enabled", m.enabled ? 1 : 0) != 0;
            m.anchor = fieldStr(*mm, "anchor", m.anchor);
            m.x = fieldInt(*mm, "x", m.x);
            m.y = fieldInt(*mm, "y", m.y);
            m.width = fieldInt(*mm, "width", m.width);
            m.height = fieldInt(*mm, "height", m.height);
            m.borderThickness =
                fieldInt(*mm, "border_thickness", m.borderThickness);
            m.opacity = fieldInt(*mm, "opacity", m.opacity);
            m.showFog = fieldInt(*mm, "show_fog", m.showFog ? 1 : 0) != 0;
            m.showBuildings =
                fieldInt(*mm, "show_buildings", m.showBuildings ? 1 : 0) != 0;
        }
    }
    if (const br::json::Value* sc = root.find("screens")) {
        if (sc->isObject()) {
            UiScreens& s = out.screens;
            s.dir = fieldStr(*sc, "dir", s.dir);
            s.defeat = fieldStr(*sc, "defeat", s.defeat);
            s.victoryHuman = fieldStr(*sc, "victory_human", s.victoryHuman);
            s.victoryKung = fieldStr(*sc, "victory_kung", s.victoryKung);

            if (const br::json::Value* st = sc->find("startup")) {
                if (st->isArray()) {
                    s.startup.clear();
                    for (const br::json::Value& item : st->items()) {
                        if (item.isObject()) {
                            UiSplashItem sp;
                            sp.image = fieldStr(item, "image", "");
                            sp.durationMs =
                                fieldInt(item, "duration_ms", 2400);
                            if (!sp.image.empty())
                                s.startup.push_back(std::move(sp));
                        } else if (item.type ==
                                   br::json::Value::Type::String) {
                            const std::string img = item.asString();
                            if (!img.empty())
                                s.startup.push_back({img, 2400});
                        }
                    }
                }
            }

            auto readStrList = [](const br::json::Value& obj,
                                  const char* key,
                                  std::vector<std::string>& dst) {
                const br::json::Value* arr = obj.find(key);
                if (!arr || !arr->isArray() || arr->items().empty()) return;
                dst.clear();
                for (const br::json::Value& v : arr->items()) {
                    const std::string value = v.asString();
                    if (!value.empty()) dst.push_back(value);
                }
            };
            readStrList(*sc, "briefing_human", s.briefingHuman);
            readStrList(*sc, "briefing_kung", s.briefingKung);
        }
    }
    // Номера иконок кнопок — отдельный файл; ошибки не критичны.
    const std::string buttonsPath =
        manifest ? br::resolveRelativeAsset(*manifest, "data/ui_buttons.json")
                 : std::string("assets/data/ui_buttons.json");
    loadButtons(buttonsPath, out.buttons);
    return {};
}

std::string loadButtons(const std::string& path, UiButtons& out) {
    br::json::Value root;
    std::string err;
    if (!br::json::parseFile(path, root, err)) return err;
    if (!root.isObject()) return path + ": ожидался объект";
    if (const br::json::Value* ic = root.find("icons")) {
        if (ic->isObject()) {
            out.move = fieldInt(*ic, "move", out.move);
            out.cancel = fieldInt(*ic, "cancel", out.cancel);
            out.noHarvest = fieldInt(*ic, "no_harvest", out.noHarvest);
            out.shield = fieldInt(*ic, "shield", out.shield);
            out.blade = fieldInt(*ic, "blade", out.blade);
            out.bow = fieldInt(*ic, "bow", out.bow);
            out.horse = fieldInt(*ic, "horse", out.horse);
            out.harvestWood = fieldInt(*ic, "harvest_wood", out.harvestWood);
            out.harvestMine = fieldInt(*ic, "harvest_mine", out.harvestMine);
            out.build = fieldInt(*ic, "build", out.build);
            out.buildExtra = fieldInt(*ic, "build_extra", out.buildExtra);
            out.repair = fieldInt(*ic, "repair", out.repair);
            out.attack = fieldInt(*ic, "attack", out.attack);
            out.spellCleric = fieldInt(*ic, "spell_cleric", out.spellCleric);
            out.spellWizard = fieldInt(*ic, "spell_wizard", out.spellWizard);
            out.infoPeople = fieldInt(*ic, "info_people", out.infoPeople);
            out.infoFood = fieldInt(*ic, "info_food", out.infoFood);
            out.back = fieldInt(*ic, "back", out.back);
        }
    }
    return {};
}
