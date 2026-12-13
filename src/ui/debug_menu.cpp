// ui/debug_menu — отладочный экран: реализация.
//
// Подробное описание — в ui/debug_menu.h.
#include "ui/ui_config.h"
#include "ui/debug_menu.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/tech.h"

namespace br {

namespace {

constexpr float kRowH = 24.0f;
constexpr float kRowGap = 2.0f;
constexpr float kBtn = 20.0f;   // сторона кнопок «−» и «+»

// Номера строк экрана.
constexpr int kRowMoney = 0;
constexpr int kRowWood = 1;
constexpr int kRowTech0 = 2;      // 2..8 — семь веток (включая «Развитие»)
constexpr int kRowTech1 = 8;
constexpr int kRowUnit = 9;
constexpr int kRowCreate = 10;
constexpr int kRowKill = 11;
constexpr int kRowBuildType = 12;
constexpr int kRowBuild = 13;
constexpr int kRowFog = 14;
constexpr int kRowGodMode = 15;
constexpr int kRowSelectMission = 16;
constexpr int kRowWinMission = 17;
constexpr int kRowFinaleHuman = 18;
constexpr int kRowFinaleKung = 19;
constexpr int kRowClose = 20;
constexpr int kRows = 21;

// Порядок и id веток должны совпадать с assets/data/tech.json (core/tech.cpp).
constexpr const char* kTechIds[7] = {"archer", "blade",         "shield",
                                     "horse",  "cleric_spells", "wizard_spells",
                                     "development"};

// Уровень ветки в SideResearch по id.
int* techField(SimState& sim, int side, const std::string& id) {
    if (side < 0 || side > 1) return nullptr;
    SideResearch& r = sim.research[side];
    if (id == "archer") return &r.archer;
    if (id == "blade") return &r.blade;
    if (id == "shield") return &r.shield;
    if (id == "horse") return &r.horse;
    if (id == "cleric_spells") return &r.cleric;
    if (id == "wizard_spells") return &r.wizard;
    if (id == "development") return &r.development;
    return nullptr;
}

// Есть ли у строки числовое значение (рисуем «−» и «+»).
bool isNumeric(int row) {
    return row == kRowMoney || row == kRowWood ||
           (row >= kRowTech0 && row <= kRowTech1) || row == kRowUnit ||
           row == kRowBuildType;
}

}  // namespace

void debugAddResources(SimState& sim, int side, const Content& content,
                       int moneyDelta, int woodDelta) {
    (void)content;
    if (side < 0 || std::size_t(side) >= sim.pools.size()) return;
    ResourcePool& pool = sim.pools[std::size_t(side)];
    if (moneyDelta != 0) {
        const int kind = pool.kindOfRole("money");
        if (kind >= 0) {
            const int cur = pool.amount(side, kind);
            const int next = SDL_max(0, cur + moneyDelta);
            pool.add(side, kind, next - cur);
        }
    }
    if (woodDelta != 0) {
        const int kind = pool.kindOfRole("wood");
        if (kind >= 0) {
            const int cur = pool.amount(side, kind);
            const int next = SDL_max(0, cur + woodDelta);
            pool.add(side, kind, next - cur);
        }
    }
}

void debugSetTech(SimState& sim, const Content& content, int side,
                  const std::string& branchId, int level) {
    int* field = techField(sim, side, branchId);
    if (!field) return;
    for (const Research& r : content.tech.research) {
        if (r.id != branchId) continue;
        *field = SDL_clamp(level, 0, int(r.levels.size()));
        return;
    }
    *field = SDL_max(0, level);
}

int debugSpawnUnit(SimState& sim, const Content& content, int side, int type,
                   int cx, int cy) {
    const UnitStats* st = content.rules.unit(type);
    if (!st) return -1;
    UnitState u;
    u.id = sim.nextUnitId++;
    u.type = type;
    u.owner = side;
    u.x = cx * kCellUnits + kCellUnits / 2;
    u.y = cy * kCellUnits + kCellUnits / 2;
    u.direction = 0;
    u.hp = st->health;
    u.mana = st->mana;
    // research[2] — фиксированный массив: сторона вне 0..1 (наблюдатель или
    // значение из миссии/сейва) дала бы чтение за его границей.
    u.defense = (side >= 0 && side <= 1) ? sim.research[side].shield
                                         : st->defense;
    u.action = UnitAction::Idle;
    sim.units.push_back(u);
    return u.id;
}

void debugKillSelected(SimState& sim, const std::vector<int>& selection) {
    for (int id : selection) {
        for (UnitState& u : sim.units) {
            if (u.id != id || !u.alive) continue;
            u.hp = 0;
            u.alive = false;
            break;
        }
    }
}

int debugBuildBuilding(SimState& sim, const Content& content, int side,
                       int type, int cx, int cy) {
    const BuildingInfo* bi = content.rules.building(type);
    if (!bi) return -1;
    BuildingState b;
    b.id = sim.nextBuildingId++;
    b.type = type;
    b.owner = side;
    b.cx = cx;
    b.cy = cy;
    b.size = bi->size;
    b.hp = bi->health;
    b.buildProgress = 0;
    b.alive = true;
    sim.buildings.push_back(b);
    // Блокируем клетки здания, иначе юниты ходят сквозь него.
    const int lo = -1;
    const int hi = (bi->size >= 3) ? 1 : 0;
    for (int dy = lo; dy <= hi; ++dy)
        for (int dx = lo; dx <= hi; ++dx) {
            const int x = cx + dx;
            const int y = cy + dy;
            if (x < 0 || y < 0 || x >= sim.grid.width || y >= sim.grid.height)
                continue;
            sim.grid.blocked[std::size_t(y) * std::size_t(sim.grid.width) +
                             std::size_t(x)] = 1;
        }
    NewBuilding nb;
    nb.type = type;
    nb.owner = side;
    nb.cx = cx;
    nb.cy = cy;
    nb.size = bi->size;
    nb.stage = -1;   // готово
    sim.newBuildings.push_back(nb);
    std::printf("отладка: построено здание %d в (%d,%d)\n", type, cx, cy);
    return b.id;
}

bool runDebugMenu(SDL_Renderer* ren, br::FontAtlas& font, br::SimState& sim,
                  const br::Content& content,
                  const std::vector<int>& selection, int side,
                  bool& fogEnabled, DebugRequest& req) {
    int sel = 0;
    bool changed = false;
    bool running = true;
    int unitType = 0;
    int buildType = -1;

    std::vector<int> buildables;
    for (const BuildingInfo& bi : content.rules.buildings)
        if (bi.owner == side && bi.key != "mine") buildables.push_back(bi.id);
    if (!buildables.empty()) buildType = buildables.front();
    if (!content.rules.units.empty())
        unitType = content.rules.units.front().id;

    const float x0 = float(kWidth) * 0.16f;
    const float totalW = float(kWidth) * 0.68f;
    const float y0 = float(kHeight) * 0.07f;
    constexpr float kHeaderH = 20.0f;
    constexpr int kColSplit = 14;   // 0..13 слева, 14..20 справа
    constexpr float kColGap = 20.0f;
    const float rowW = (totalW - kColGap) * 0.5f;

    // Заголовки разделов перед строками (не выбираются мышью и стрелками).
    auto headerBefore = [](int row) -> const char* {
        if (row == kRowMoney) return "РЕСУРСЫ";
        if (row == kRowTech0) return "ИССЛЕДОВАНИЯ";
        if (row == kRowUnit) return "ЮНИТЫ";
        if (row == kRowBuildType) return "ЗДАНИЯ";
        if (row == kRowFog) return "КАРТА";
        if (row == kRowClose) return "ЗАКРЫТЬ";
        return nullptr;
    };
    auto xFor = [&](int row) {
        return x0 + (row >= kColSplit ? rowW + kColGap : 0.0f);
    };
    auto yFor = [&](int row) {
        const int colStart = row >= kColSplit ? kColSplit : 0;
        float y = y0;
        for (int i = colStart; i < row; ++i) {
            if (headerBefore(i)) y += kHeaderH;
            y += kRowH + kRowGap;
        }
        if (headerBefore(row)) y += kHeaderH;
        return y;
    };

    auto rowRect = [&](int i) {
        return SDL_FRect{xFor(i), yFor(i), rowW, kRowH};
    };
    auto minusRect = [&](int i) {
        const SDL_FRect r = rowRect(i);
        return SDL_FRect{r.x + r.w - 2.0f * kBtn - 10.0f, r.y + 2.0f, kBtn, kBtn};
    };
    auto plusRect = [&](int i) {
        const SDL_FRect r = rowRect(i);
        return SDL_FRect{r.x + r.w - kBtn - 6.0f, r.y + 2.0f, kBtn, kBtn};
    };
    auto inside = [](const SDL_FRect& r, float x, float y) {
        return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
    };

    auto action = [&](int row) {
        if (row == kRowCreate) {
            req.spawnType = unitType;
            running = false;
        } else if (row == kRowKill) {
            debugKillSelected(sim, selection);
            changed = true;
            std::printf("отладка: убито %zu\n", selection.size());
        } else if (row == kRowBuild) {
            if (buildType >= 0) {
                req.buildType = buildType;
                running = false;
            }
        } else if (row == kRowFog) {
            fogEnabled = !fogEnabled;
            changed = true;
        } else if (row == kRowGodMode) {
            sim.godMode = !sim.godMode;
            changed = true;
        } else if (row == kRowSelectMission) {
            req.selectMission = true;
            running = false;
        } else if (row == kRowWinMission) {
            req.winMission = true;
            running = false;
        } else if (row == kRowFinaleHuman) {
            req.finaleCamp = 1;
            running = false;
        } else if (row == kRowFinaleKung) {
            req.finaleCamp = 2;
            running = false;
        } else if (row == kRowClose) {
            running = false;
        }
    };

    auto adjust = [&](int row, int delta) {
        if (row == kRowMoney) {
            debugAddResources(sim, side, content, delta * 100, 0);
            changed = true;
        } else if (row == kRowWood) {
            debugAddResources(sim, side, content, 0, delta * 100);
            changed = true;
        } else if (row >= kRowTech0 && row <= kRowTech1) {
            const std::string id = kTechIds[row - kRowTech0];
            int* field = techField(sim, side, id);
            if (!field) return;
            int maxLevel = 3;
            for (const Research& r : content.tech.research)
                if (r.id == id) maxLevel = int(r.levels.size());
            *field = SDL_clamp(*field + delta, 0, maxLevel);
            changed = true;
        } else if (row == kRowUnit) {
            if (content.rules.units.empty()) return;
            int idx = 0;
            for (std::size_t i = 0; i < content.rules.units.size(); ++i)
                if (content.rules.units[i].id == unitType) idx = int(i);
            idx = (idx + delta + int(content.rules.units.size())) %
                  int(content.rules.units.size());
            unitType = content.rules.units[std::size_t(idx)].id;
        } else if (row == kRowBuildType) {
            if (buildables.empty()) return;
            int idx = 0;
            for (std::size_t i = 0; i < buildables.size(); ++i)
                if (buildables[i] == buildType) idx = int(i);
            idx = (idx + delta + int(buildables.size())) % int(buildables.size());
            buildType = buildables[std::size_t(idx)];
        } else if (row == kRowFog) {
            fogEnabled = !fogEnabled;
            changed = true;
        } else if (row == kRowGodMode) {
            sim.godMode = !sim.godMode;
            changed = true;
        }
    };

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            if (ev.type == SDL_EVENT_QUIT) return changed;
            if (ev.type == SDL_EVENT_KEY_DOWN) {
                const SDL_Scancode sc = ev.key.scancode;
                if (sc == SDL_SCANCODE_ESCAPE) {
                    running = false;
                } else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
                    sel = (sel + kRows - 1) % kRows;
                } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
                    sel = (sel + 1) % kRows;
                } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
                    adjust(sel, -1);
                } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
                    adjust(sel, +1);
                } else if (sc == SDL_SCANCODE_RETURN ||
                           sc == SDL_SCANCODE_KP_ENTER ||
                           sc == SDL_SCANCODE_SPACE) {
                    action(sel);
                }
            } else if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                for (int i = 0; i < kRows; ++i)
                    if (inside(rowRect(i), ev.motion.x, ev.motion.y)) sel = i;
            } else if (ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
                       ev.button.button == SDL_BUTTON_LEFT) {
                bool handled = false;
                for (int i = 0; i < kRows && !handled; ++i) {
                    if (isNumeric(i) && inside(minusRect(i), ev.button.x,
                                               ev.button.y)) {
                        sel = i;
                        adjust(i, -1);
                        handled = true;
                    } else if (isNumeric(i) && inside(plusRect(i), ev.button.x,
                                                      ev.button.y)) {
                        sel = i;
                        adjust(i, +1);
                        handled = true;
                    } else if (inside(rowRect(i), ev.button.x, ev.button.y)) {
                        sel = i;
                        if (!isNumeric(i)) action(i);
                        handled = true;
                    }
                }
            }
        }

        // Отрисовка.
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        const std::string title = "ОТЛАДКА";
        const int tw = font.textWidth(title, 2);
        font.draw(ren, (float(kWidth) - float(tw)) / 2.0f,
                  float(kHeight) * 0.015f, 2, title,
                  SDL_Color{255, 220, 60, 255});

        for (int i = 0; i < kRows; ++i) {
            if (const char* h = headerBefore(i)) {
                font.draw(ren, xFor(i), yFor(i) - kHeaderH + 3.0f, 1, h,
                          SDL_Color{120, 200, 255, 255});
            }
            const SDL_FRect r = rowRect(i);
            if (i == sel) {
                SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                SDL_RenderFillRect(ren, &r);
            }
            const SDL_Color c = i == sel ? SDL_Color{0, 0, 0, 255}
                                         : SDL_Color{230, 230, 230, 255};

            std::string label;
            std::string value;
            if (i == kRowMoney) {
                label = "Золото";
                const std::size_t poolSide = (side == 1) ? 1 : 0;
                const ResourcePool& p = sim.pools[poolSide];
                const int kind = p.kindOfRole("money");
                value = std::to_string(kind >= 0 ? p.amount(side, kind) : 0);
            } else if (i == kRowWood) {
                label = "Лес";
                const std::size_t poolSide = (side == 1) ? 1 : 0;
                const ResourcePool& p = sim.pools[poolSide];
                const int kind = p.kindOfRole("wood");
                value = std::to_string(kind >= 0 ? p.amount(side, kind) : 0);
            } else if (i >= kRowTech0 && i <= kRowTech1) {
                const std::string id = kTechIds[i - kRowTech0];
                for (const Research& rr : content.tech.research)
                    if (rr.id == id) label = rr.name;
                const int* f = techField(sim, side, id);
                value = f ? std::to_string(*f) : "0";
            } else if (i == kRowUnit) {
                label = "Тип юнита";
                for (const UnitStats& u : content.rules.units)
                    if (u.id == unitType) value = u.name;
                value += " (" + std::to_string(unitType) + ")";
            } else if (i == kRowCreate) {
                label = "Создать юнита";
            } else if (i == kRowKill) {
                label = "Убить выделенных (" +
                        std::to_string(selection.size()) + ")";
            } else if (i == kRowBuildType) {
                label = "Тип здания";
                for (const BuildingInfo& b : content.rules.buildings)
                    if (b.id == buildType) value = b.name;
                value += " (" + std::to_string(buildType) + ")";
            } else if (i == kRowBuild) {
                label = "Построить здание";
            } else if (i == kRowFog) {
                label = std::string("Туман войны: ") +
                        (fogEnabled ? "ВКЛ" : "ВЫКЛ");
            } else if (i == kRowGodMode) {
                label = std::string("Бессмертие: ") +
                        (sim.godMode ? "ВКЛ" : "ВЫКЛ");
            } else if (i == kRowSelectMission) {
                label = "Выбор миссии";
            } else if (i == kRowWinMission) {
                label = "Выиграть миссию";
            } else if (i == kRowFinaleHuman) {
                label = "Финал: Люди";
            } else if (i == kRowFinaleKung) {
                label = "Финал: Кунги";
            } else {
                label = "Закрыть";
            }

            font.draw(ren, r.x + 8.0f, r.y + 7.0f, 1, label, c);

            if (isNumeric(i)) {
                const int vw = font.textWidth(value, 1);
                font.draw(ren, minusRect(i).x - 10.0f - float(vw), r.y + 7.0f, 1,
                          value, c);
                for (int b = 0; b < 2; ++b) {
                    const SDL_FRect br = b == 0 ? minusRect(i) : plusRect(i);
                    SDL_SetRenderDrawColor(ren, i == sel ? 0 : 70,
                                           i == sel ? 0 : 70, i == sel ? 0 : 70,
                                           255);
                    SDL_RenderFillRect(ren, &br);
                    SDL_SetRenderDrawColor(ren, 255, 220, 60, 255);
                    SDL_RenderRect(ren, &br);
                    const SDL_FRect hbar{br.x + 4.0f, br.y + kBtn / 2.0f - 1.5f,
                                         kBtn - 8.0f, 3.0f};
                    SDL_RenderFillRect(ren, &hbar);
                    if (b == 1) {
                        const SDL_FRect vbar{br.x + kBtn / 2.0f - 1.5f,
                                             br.y + 4.0f, 3.0f, kBtn - 8.0f};
                        SDL_RenderFillRect(ren, &vbar);
                    }
                }
            }
        }

        const float footerY =
            std::max(yFor(kColSplit - 1), yFor(kRows - 1)) + kRowH + 8.0f;
        font.draw(ren, x0, footerY, 1,
                  "стрелки: выбор/значение, «−»/«+», Enter — действие, Esc — закрыть",
                  SDL_Color{150, 150, 150, 255});
        SDL_RenderPresent(ren);
        SDL_Delay(16);
    }
    return changed;
}

}  // namespace br
