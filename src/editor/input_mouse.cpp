#include "editor/input_internal.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "core/map.h"
#include "core/rules.h"
#include "core/sprites.h"
#include "editor/document.h"
#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/layout.h"
#include "editor/ui_helpers.h"
#include "editor/ui_shell.h"
#include "editor/operations.h"
#include "editor/selection.h"
#include "render/atlas.h"
#include "render/units.h"

namespace ed {

namespace {

bool runContextAction(ContextAction action, EditorRuntime& rt,
                      bool& painting) {
    br::Content& content = *rt.content;
    auto sendKey = [&](SDL_Keycode key, SDL_Keymod mod = 0) {
        SDL_Event ke{};
        ke.type = SDL_EVENT_KEY_DOWN;
        ke.key.key = key;
        ke.key.mod = mod;
        handleEditorKeyEvent(ke, rt);
    };
    const int cx = gEdit.lastCellX;
    const int cy = gEdit.lastCellY;
    switch (action) {
        case ContextAction::TerrainBrush:
            gEdit.terrainTool = TerrainTool::Brush;
            gEdit.doc.status = "инструмент: кисть";
            return true;
        case ContextAction::TerrainFill:
            gEdit.terrainTool = TerrainTool::Fill;
            gEdit.doc.status = "инструмент: заливка (ЛКМ по карте)";
            return true;
        case ContextAction::TerrainPick:
            gEdit.terrainTool = TerrainTool::Pick;
            gEdit.doc.status = "инструмент: пипетка";
            return true;
        case ContextAction::TerrainSelect:
            gEdit.terrainTool = TerrainTool::Select;
            gEdit.doc.status = "инструмент: выделение (ЛКМ протяжка)";
            return true;
        case ContextAction::SelectAll:
            sendKey(SDLK_A, SDL_KMOD_CTRL);
            return true;
        case ContextAction::Copy:
            sendKey(SDLK_C, SDL_KMOD_CTRL);
            return true;
        case ContextAction::Cut:
            sendKey(SDLK_X, SDL_KMOD_CTRL);
            return true;
        case ContextAction::Paste: {
            if (gClipboard.w <= 0 || cx < 0 || cy < 0) {
                gEdit.doc.status = "буфер пуст или клетка не выбрана";
                return true;
            }
            std::string err;
            if (pasteTiles(gEdit.doc, cx, cy, gClipboard.w, gClipboard.h,
                           gClipboard.tiles, &err))
                gEdit.doc.status = "вставлено";
            else
                gEdit.doc.status = "ошибка: " + err;
            return true;
        }
        case ContextAction::UnitSide:
            gEdit.unitSide = (gEdit.unitSide + 1) % 3;
            gEdit.doc.status =
                "сторона юнита: " + std::to_string(gEdit.unitSide);
            return true;
        case ContextAction::UnitLevel:
        case ContextAction::UnitDirection: {
            if (cx < 0 || cy < 0) return true;
            for (const br::UnitRecord& u : gEdit.doc.map.units)
                if (u.x == cx && u.y == cy) {
                    int level = u.level;
                    int dir = u.direction;
                    if (action == ContextAction::UnitLevel)
                        level = (level + 1) % 4;
                    else
                        dir = (dir + 1) % 8;
                    std::string err;
                    if (setUnitProperties(gEdit.doc, cx, cy, level, dir,
                                          &err))
                        gEdit.doc.status = "свойства юнита изменены";
                    else
                        gEdit.doc.status = "ошибка: " + err;
                    return true;
                }
            gEdit.doc.status = "в клетке нет юнита";
            return true;
        }
        case ContextAction::UnitErase:
            if (cx < 0 || cy < 0) return true;
            if (!eraseUnit(gEdit.doc, cx, cy))
                gEdit.doc.status = "здесь нет юнита";
            return true;
        case ContextAction::BuildingErase:
            if (cx < 0 || cy < 0) return true;
            if (!eraseBuilding(gEdit.doc, cx, cy))
                gEdit.doc.status = "здесь нет здания";
            return true;
        case ContextAction::ZoneSide:
            if (gEdit.selectedZone < 0 ||
                gEdit.selectedZone >= int(gEdit.doc.mission.zones.size())) {
                gEdit.doc.status = "выберите зону";
                return true;
            }
            sendKey(SDLK_R);
            return true;
        case ContextAction::ZoneDelete:
            sendKey(SDLK_DELETE);
            return true;
        case ContextAction::ZoneName:
            sendKey(SDLK_N);
            return true;
        case ContextAction::TriggerAdd:
            sendKey(SDLK_INSERT);
            return true;
        case ContextAction::TriggerWhen:
        case ContextAction::TriggerThen:
        case ContextAction::TriggerZone:
        case ContextAction::TriggerSide:
        case ContextAction::TriggerCount:
        case ContextAction::TriggerTicks:
        case ContextAction::TriggerName:
        case ContextAction::TriggerText:
        case ContextAction::TriggerDelete: {
            if (gEdit.selectedTrigger < 0 ||
                gEdit.selectedTrigger >=
                    int(gEdit.doc.mission.triggers.size())) {
                gEdit.doc.status = "выберите триггер";
                return true;
            }
            SDL_Keycode key = SDLK_Q;
            if (action == ContextAction::TriggerThen) key = SDLK_E;
            else if (action == ContextAction::TriggerZone) key = SDLK_Z;
            else if (action == ContextAction::TriggerSide) key = SDLK_R;
            else if (action == ContextAction::TriggerCount) key = SDLK_C;
            else if (action == ContextAction::TriggerTicks) key = SDLK_T;
            else if (action == ContextAction::TriggerName) key = SDLK_N;
            else if (action == ContextAction::TriggerText) key = SDLK_M;
            else if (action == ContextAction::TriggerDelete)
                key = SDLK_DELETE;
            sendKey(key);
            return true;
        }
        default:
            return false;
    }
    (void)content;
    (void)painting;
}

}  // namespace

void handleEditorOtherEvent(const SDL_Event& ev, EditorRuntime& rt) {
    br::MapData& map = gEdit.doc.map;
    br::Content& content = *rt.content;
    br::Rules& rules = *rt.rules;
    br::UnitCatalog& catalog = *rt.catalog;
    br::TileAtlas& atlas = *rt.atlas;
    br::UnitAtlas& unitAtlas = *rt.unitAtlas;
    FileOps& files = *rt.files;
    bool& painting = *rt.painting;
    (void)atlas;
    (void)unitAtlas;
    constexpr int kPalCols = kPaletteCols;
    constexpr int kPalRows = kPaletteRows;
    constexpr int kPalCell = kPaletteCell;
    switch (ev.type) {
                case SDL_EVENT_QUIT:
                    files.requestQuit();
                    break;

                case SDL_EVENT_WINDOW_FOCUS_LOST:
                    painting = false;
                    gEdit.doc.endBatch();
                    gOverPalette = false;
                    break;

                case SDL_EVENT_MOUSE_MOTION: {
                    if (files.modalOpen() || ed::dialogPending())
                        break;
                    gEdit.hoverTopAction = hitTopAction(ev.motion.x,
                                                         ev.motion.y);
                    gEdit.hoverModeTab = hitModeTab(ev.motion.x,
                                                    ev.motion.y);
                    gEdit.hoverRightTab = hitRightTab(ev.motion.x,
                                                      ev.motion.y);
                    SDL_FRect pal;
                    paletteRect(pal);
                    gOverPalette = ev.motion.x >= pal.x &&
                                   ev.motion.x < pal.x + pal.w &&
                                   ev.motion.y >= pal.y &&
                                   ev.motion.y < pal.y + pal.h;
                    mouseToCell(ev.motion.x, ev.motion.y, map);
                    if (painting && !gOverPalette && gEdit.mode <= 2 &&
                        !gEdit.selecting) {
                        if ((gEdit.mode == 0 && gEdit.lockTerrain) ||
                            (gEdit.mode == 1 && gEdit.lockUnits) ||
                            (gEdit.mode == 2 && gEdit.lockBuildings)) {
                            gEdit.doc.status = "слой заблокирован";
                            break;
                        }
                        std::string err;
                        if (gEdit.mode == 1)
                            ed::placeUnit(gEdit.doc, content, gCursorX, gCursorY,
                                          gEdit.unitType, gEdit.unitSide, &err);
                        else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                                 gEdit.buildType < buildingCount()) {
                            const BuildingBrush& b =
                                gBuildings[std::size_t(gEdit.buildType)];
                            ed::placeBuilding(gEdit.doc, content, gCursorX,
                                              gCursorY, b.center, b.size, &err);
                        } else {
                            ed::paintCell(gEdit.doc, gCursorX, gCursorY,
                                          gEdit.brush);
                        }
                        if (!err.empty()) gEdit.doc.status = "ошибка: " + err;
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_WHEEL: {
                    if (files.modalOpen() || ed::dialogPending())
                        break;
                    // В SDL3 у события колеса нет поля модификаторов —
                    // состояние Ctrl спрашиваем отдельно.
                    const bool ctrlDown = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
                    SDL_FRect pal;
                    paletteRect(pal);
                    const bool overPalette =
                        ev.wheel.mouse_x >= pal.x &&
                        ev.wheel.mouse_x < pal.x + pal.w &&
                        ev.wheel.mouse_y >= pal.y &&
                        ev.wheel.mouse_y < pal.y + pal.h;
                    const float viewX = gEdit.imguiShell ? gEdit.viewX : 0.0f;
                    const float viewY = gEdit.imguiShell ? gEdit.viewY : 0.0f;
                    const float viewW = gEdit.imguiShell
                        ? gEdit.viewW : float(kCanvasWidth - kPanelWidth);
                    const float viewH = gEdit.imguiShell
                        ? gEdit.viewH : float(kCanvasHeight);
                    const bool overMap =
                        ev.wheel.mouse_x >= viewX &&
                        ev.wheel.mouse_x < viewX + viewW &&
                        ev.wheel.mouse_y >= viewY &&
                        ev.wheel.mouse_y < viewY + viewH;
                    if (ctrlDown || (overMap && !overPalette)) {
                        // Ctrl+колесо — масштаб; точка под курсором остаётся
                        // на месте, чтобы не терять место правки.
                        gZoomIdx = ev.wheel.y > 0 ? zoomUp(gZoomIdx)
                                                  : zoomDown(gZoomIdx);
                        zoomCameraAt(gCam, map, ev.wheel.mouse_x - viewX,
                                     ev.wheel.mouse_y - viewY,
                                     zoomValue(gZoomIdx),
                                     1, 8);
                    } else if (overPalette && gEdit.mode == ModeTerrain) {
                        const int delta = ev.wheel.y > 0 ? -kPalCols : kPalCols;
                        const int maxTiles = int(gValidTiles.size());
                        gEdit.paletteFirst =
                            SDL_clamp(gEdit.paletteFirst + delta, 0,
                                      std::max(0, maxTiles - kPalCols * kPalRows));
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                    if (files.modalOpen()) {
                        painting = false;
                        gEdit.doc.endBatch();
                        if (ev.button.button != SDL_BUTTON_LEFT) break;
                        const int hit = ed::FileOps::hitConfirmButton(
                            ev.button.x, ev.button.y);
                        if (hit >= 0) {
                            files.clickConfirmButton(hit);
                        }
                        break;
                    }
                    if (ed::dialogPending()) {
                        painting = false;
                        gEdit.doc.endBatch();
                        break;
                    }
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        const int rightTab = hitRightTab(ev.button.x,
                                                         ev.button.y);
                        if (rightTab >= 0) {
                            if (rightTab == 3) {
                                refreshProblems(content);
                                gEdit.doc.status =
                                    "проблемы: F8 или Esc — закрыть";
                            } else {
                                gEdit.rightTab =
                                    static_cast<RightTab>(rightTab);
                            }
                            break;
                        }
                        const int modeHit = hitModeTab(ev.button.x,
                                                       ev.button.y);
                        if (modeHit >= 0) {
                            gEdit.mode = static_cast<EditorMode>(modeHit);
                            gEdit.doc.status =
                                editorModeStatus(gEdit.mode);
                            painting = false;
                            gEdit.selecting = false;
                            gEdit.zoneDrag = false;
                            gEdit.doc.endBatch();
                            break;
                        }
                        const int actionHit = hitTopAction(ev.button.x,
                                                           ev.button.y);
                        if (actionHit >= 0) {
                            const TopAction action =
                                static_cast<TopAction>(actionHit);
                            if (!executeTopAction(action, files, content)) {
                                gEdit.doc.status =
                                    "действие сейчас недоступно";
                            }
                            break;
                        }
                        const int contextHit = hitContextButton(
                            ev.button.x, ev.button.y);
                        if (contextHit >= 0) {
                            runContextAction(contextActionAt(contextHit), rt,
                                             painting);
                            break;
                        }
                    }
                    if (ev.button.button != SDL_BUTTON_LEFT) {
                        // Ниже обрабатываются только явные действия ПКМ/ЛКМ;
                        // средняя кнопка не должна случайно нажимать UI.
                    }

                    // Файловые кнопки: открыть, сохранить как, новый.
                    const int hitFile = ed::FileOps::hitFileButton(
                        ev.button.x, ev.button.y);
                    if (hitFile >= 0 && ev.button.button == SDL_BUTTON_LEFT) {
                        files.clickFileButton(hitFile);
                        break;
                    }

                    SDL_FRect pal;
                    paletteRect(pal);

                    // Строки свойств миссии — раньше палитры, они ниже неё.
                    SDL_FRect rows[4];
                    ed::propertyRects(rows);
                    int hitRow = -1;
                    for (int i = 0; i < 4; ++i) {
                        if (ev.button.x >= rows[i].x && ev.button.x < rows[i].x + rows[i].w &&
                            ev.button.y >= rows[i].y && ev.button.y < rows[i].y + rows[i].h) {
                            hitRow = i;
                        }
                    }
                    if (hitRow >= 0 &&
                        (ev.button.button != SDL_BUTTON_LEFT || !gMetaOk))
                        break;
                    if (hitRow >= 0 && gMetaOk &&
                        ev.button.button == SDL_BUTTON_LEFT) {
                        // Набор тайлов: следующий по кругу, подгрузка в цикле.
                        if (hitRow == 0) {
                            const std::string cur = getString(gTileset, "id");
                            int next = 0;
                            for (int i = 0; i < kTilesetCount; ++i)
                                if (cur == kTilesets[i].id) next = (i + 1) % kTilesetCount;
                            gPendingTileset = kTilesets[next].id;
                            gEdit.doc.status = "загрузка набора тайлов…";
                        } else if (hitRow == 1) {
                            const int h = gEdit.doc.mission.human;
                            const int next = h > 0 ? 0 : 1;
                            gEdit.doc.change();
                            gEdit.doc.setMissionHuman(next);
                            setNumber(gMission, "human", next);
                            br::setMapSection(map, 3, br::json::dump(gMission));
                        } else if (hitRow == 2) {
                            const double idx = getNumber(gMusic, "index", 0);
                            setNumber(gMusic, "index", std::fmod(idx + 1.0, 8.0));
                            applySection(map, 4, gMusic);
                        } else {
                            const std::string m = getString(gMusic, "mode");
                            setField(gMusic, "mode", m == "auto" ? "fixed" : "auto");
                            applySection(map, 4, gMusic);
                        }
                        break;
                    }

                    const bool inPal = ev.button.x >= pal.x && ev.button.x < pal.x + pal.w &&
                                       ev.button.y >= pal.y && ev.button.y < pal.y + pal.h;
                    gOverPalette = inPal;
                    if (inPal && ev.button.button == SDL_BUTTON_LEFT &&
                        gEdit.rightTab != RightTab::Palette) {
                        if (gEdit.rightTab == RightTab::Layers) {
                            bool isLock = false;
                            const int row = hitLayerControl(ev.button.x,
                                                            ev.button.y,
                                                            &isLock);
                            if (row >= 0) {
                                toggleLayerControl(row, isLock);
                                gEdit.doc.status =
                                    std::string("слой ") +
                                    (isLock ? "блокировка изменена"
                                            : "видимость изменена");
                            }
                        }
                        break;
                    }
                    if (inPal && ev.button.button == SDL_BUTTON_LEFT) {
                        const int col = int((ev.button.x - pal.x) / kPalCell);
                        const int row = int((ev.button.y - pal.y) / kPalCell);
                        if (gEdit.mode == 2) {
                            const int b = row * kPalCols + col;
                            if (b >= 0 && b < buildingCount()) {
                                gEdit.buildType = b;
                                std::printf("здание: %s (тайл %d, %dx%d)\n",
                                            gBuildings[std::size_t(b)].name.c_str(), gBuildings[std::size_t(b)].center,
                                            gBuildings[std::size_t(b)].size, gBuildings[std::size_t(b)].size);
                            }
                        } else if (gEdit.mode == 1) {
                            const int slot = row * kPalCols + col;
                            const int t = (slot >= 0 && std::size_t(slot) < catalog.units.size())
                                              ? catalog.units[std::size_t(slot)].id
                                              : -1;
                            if (t >= 0) {
                                gEdit.unitType = t;
                                // Подробные сведения о типе — в консоль.
                                if (const br::UnitSprite* d = catalog.byId(t)) {
                                    std::printf("%s: кадров %d, шаг %d тиков (%.1f fps), "
                                                "скорость %d (диаг. %d), %d тактов/пиксель\n",
                                                d->name.c_str(), d->frames, d->stepTicks,
                                                d->animFps, d->moveSpeed, d->moveDiag,
                                                d->moveTicksPerPixel);
                                }
                                if (const br::UnitStats* st = rules.unit(t)) {
                                    std::printf("  здоровье %d, мана %d, удар %d, "
                                                "защита %d, видимость %d, скан %d\n",
                                                st->health, st->mana, st->attack,
                                                st->defense, st->sight, st->scan);
                                }
                            }
                        } else if (gEdit.mode == 3) {
                            const int slot = row * kPalCols + col;
                            if (slot >= 0 &&
                                slot < int(gEdit.doc.mission.zones.size())) {
                                gEdit.selectedZone = slot;
                                gEdit.selectedTrigger = -1;
                                gEdit.doc.status =
                                    "выбрана зона " +
                                    std::to_string(
                                        gEdit.doc.mission
                                            .zones[std::size_t(slot)]
                                            .id);
                            }
                        } else if (gEdit.mode == 4) {
                            const int slot = row * kPalCols + col;
                            if (slot >= 0 &&
                                slot <
                                    int(gEdit.doc.mission.triggers.size())) {
                                gEdit.selectedTrigger = slot;
                                gEdit.selectedZone = -1;
                                gEdit.doc.status =
                                    "выбран триггер " +
                                    std::to_string(
                                        gEdit.doc.mission
                                            .triggers[std::size_t(slot)]
                                            .id);
                            }
                        } else {
                            const int slot =
                                gEdit.paletteFirst + row * kPalCols + col;
                            if (slot >= 0 &&
                                std::size_t(slot) < gValidTiles.size())
                                gEdit.brush =
                                    gValidTiles[std::size_t(slot)];
                        }
                    } else if (ev.button.button == SDL_BUTTON_LEFT) {
                        gEdit.doc.beginBatch();
                        painting = true;
                        mouseToCell(ev.button.x, ev.button.y, map);
                        std::string err;
                        if (gEdit.mode == 0 &&
                            (SDL_GetModState() & SDL_KMOD_SHIFT) != 0) {
                            gEdit.selecting = true;
                            gEdit.hasSelection = false;
                            gEdit.selectStartX = gCursorX;
                            gEdit.selectStartY = gCursorY;
                            gEdit.doc.status =
                                "выделение области: отпустите кнопку";
                        } else if (gEdit.mode == 0 &&
                                   gEdit.terrainTool == TerrainTool::Fill) {
                            painting = false;
                            if (gCursorX >= 0 && gCursorY >= 0 &&
                                ed::floodFill(gEdit.doc, gCursorX, gCursorY,
                                              gEdit.brush))
                                gEdit.doc.status = "заливка выполнена";
                            else
                                gEdit.doc.status = "ошибка заливки";
                            gEdit.doc.endBatch();
                        } else if (gEdit.mode == 0 &&
                                   gEdit.terrainTool == TerrainTool::Pick) {
                            painting = false;
                            if (pickCell(map, gCursorX, gCursorY))
                                gEdit.doc.status = "пипетка: тайл взят";
                            gEdit.doc.endBatch();
                        } else if (gEdit.mode == 0 &&
                                   gEdit.terrainTool == TerrainTool::Select) {
                            gEdit.selecting = true;
                            gEdit.hasSelection = false;
                            gEdit.selectStartX = gCursorX;
                            gEdit.selectStartY = gCursorY;
                            gEdit.doc.status =
                                "выделение области: отпустите кнопку";
                        } else if ((gEdit.mode == ModeUnits ||
                                    gEdit.mode == ModeBuildings) &&
                                   gEdit.terrainTool == TerrainTool::Select) {
                            painting = false;
                            gEdit.doc.endBatch();
                            if (gCursorX >= 0 && gCursorY >= 0) {
                                if (gEdit.mode == ModeUnits)
                                    selectUnitAt(gCursorX, gCursorY);
                                else
                                    selectBuildingAt(gCursorX, gCursorY);
                            }
                        } else if (gEdit.mode == 3) {
                            if (gCursorX < 0 || gCursorY < 0) {
                                painting = false;
                                gEdit.doc.endBatch();
                                break;
                            }
                            gEdit.zoneDrag = true;
                            gEdit.zoneDragX = gCursorX;
                            gEdit.zoneDragY = gCursorY;
                            gEdit.doc.status =
                                "отпустите кнопку, чтобы задать зону";
                        } else if (gEdit.mode == 4) {
                            painting = false;
                            gEdit.doc.endBatch();
                            if (gCursorX >= 0 && gCursorY >= 0)
                                selectTriggerAtZoneCell(gCursorX, gCursorY);
                        } else if (gEdit.mode == 0 && gEdit.lockTerrain) {
                            painting = false;
                            gEdit.doc.endBatch();
                            gEdit.doc.status = "рельеф заблокирован";
                        } else if (gEdit.mode == 1 && gEdit.lockUnits) {
                            painting = false;
                            gEdit.doc.endBatch();
                            gEdit.doc.status = "юниты заблокированы";
                        } else if (gEdit.mode == 2 && gEdit.lockBuildings) {
                            painting = false;
                            gEdit.doc.endBatch();
                            gEdit.doc.status = "здания заблокированы";
                        } else if (gEdit.mode == 1)
                            ed::placeUnit(gEdit.doc, content, gCursorX, gCursorY,
                                          gEdit.unitType, gEdit.unitSide, &err);
                        else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                                 gEdit.buildType < buildingCount()) {
                            const BuildingBrush& b =
                                gBuildings[std::size_t(gEdit.buildType)];
                            ed::placeBuilding(gEdit.doc, content, gCursorX,
                                              gCursorY, b.center, b.size, &err);
                        } else {
                            ed::paintCell(gEdit.doc, gCursorX, gCursorY,
                                          gEdit.brush);
                        }
                        if (gEdit.mode <= 2 && !err.empty())
                            gEdit.doc.status = "ошибка: " + err;
                    } else if (ev.button.button == SDL_BUTTON_RIGHT && !inPal) {
                        mouseToCell(ev.button.x, ev.button.y, map);
                        if (gEdit.mode == 1) {
                            if (gEdit.lockUnits)
                                gEdit.doc.status = "юниты заблокированы";
                            else if (!ed::eraseUnit(gEdit.doc, gCursorX,
                                                    gCursorY))
                                gEdit.doc.status = "здесь нет юнита";
                            else
                                clearUnitBuildingSelection();
                        } else if (gEdit.mode == 2) {
                            if (gEdit.lockBuildings)
                                gEdit.doc.status = "здания заблокированы";
                            else if (!ed::eraseBuilding(gEdit.doc, gCursorX,
                                                        gCursorY))
                                gEdit.doc.status = "здесь нет здания";
                            else
                                clearUnitBuildingSelection();
                        } else if (gEdit.mode == 3) {
                            gEdit.selectedZone = ed::zoneIndexAt(
                                gEdit.doc.mission, gCursorX, gCursorY);
                            gEdit.selectedTrigger = -1;
                            gEdit.doc.status = gEdit.selectedZone >= 0
                                                   ? "зона выбрана"
                                                   : "здесь нет зоны";
                        } else if (gEdit.mode == 4) {
                            // В режиме триггеров ПКМ не меняет карту.
                        } else {
                            pickCell(map, gCursorX, gCursorY);
                        }
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_BUTTON_UP:
                    if (ev.button.button == SDL_BUTTON_LEFT) {
                        if (gEdit.selecting) {
                            gEdit.selecting = false;
                            if (gCursorX >= 0 && gCursorY >= 0 &&
                                gEdit.selectStartX >= 0 &&
                                gEdit.selectStartY >= 0) {
                                gEdit.selX0 = std::min(gEdit.selectStartX,
                                                       gCursorX);
                                gEdit.selY0 = std::min(gEdit.selectStartY,
                                                       gCursorY);
                                gEdit.selX1 = std::max(gEdit.selectStartX,
                                                       gCursorX);
                                gEdit.selY1 = std::max(gEdit.selectStartY,
                                                       gCursorY);
                                gEdit.hasSelection = true;
                                gEdit.doc.status =
                                    "выделено: " +
                                    std::to_string(gEdit.selX1 -
                                                   gEdit.selX0 + 1) +
                                    "x" +
                                    std::to_string(gEdit.selY1 -
                                                   gEdit.selY0 + 1);
                            }
                        }
                        if (gEdit.zoneDrag && gEdit.mode == 3) {
                            gEdit.zoneDrag = false;
                            if (gCursorX >= 0 && gCursorY >= 0 &&
                                gEdit.zoneDragX >= 0 &&
                                gEdit.zoneDragY >= 0) {
                                const int x0 =
                                    std::min(gEdit.zoneDragX, gCursorX);
                                const int y0 =
                                    std::min(gEdit.zoneDragY, gCursorY);
                                const int x1 =
                                    std::max(gEdit.zoneDragX, gCursorX);
                                const int y1 =
                                    std::max(gEdit.zoneDragY, gCursorY);
                                if (x0 == x1 && y0 == y1) {
                                    gEdit.selectedZone = ed::zoneIndexAt(
                                        gEdit.doc.mission, gCursorX, gCursorY);
                                    gEdit.selectedTrigger = -1;
                                    gEdit.doc.status =
                                        gEdit.selectedZone >= 0
                                            ? "зона выбрана"
                                            : "здесь нет зоны";
                                } else {
                                std::string err;
                                if (gEdit.selectedZone >= 0 &&
                                    gEdit.selectedZone <
                                        int(gEdit.doc.mission.zones.size())) {
                                    br::Zone z = gEdit.doc.mission.zones[
                                        std::size_t(gEdit.selectedZone)];
                                    z.x = x0;
                                    z.y = y0;
                                    z.w = x1 - x0 + 1;
                                    z.h = y1 - y0 + 1;
                                    if (ed::updateZone(gEdit.doc,
                                                       gEdit.selectedZone, z,
                                                       &err))
                                        gEdit.doc.status =
                                            "размер зоны изменён";
                                    else
                                        gEdit.doc.status =
                                            "ошибка: " + err;
                                } else {
                                    br::Zone z;
                                    z.id = -1;
                                    z.name =
                                        "Зона " +
                                        std::to_string(
                                            gEdit.doc.mission.zones.size() +
                                            1);
                                    z.x = x0;
                                    z.y = y0;
                                    z.w = x1 - x0 + 1;
                                    z.h = y1 - y0 + 1;
                                    const int idx =
                                        ed::addZone(gEdit.doc, z, &err);
                                    if (idx >= 0) {
                                        gEdit.selectedZone = idx;
                                        gEdit.selectedTrigger = -1;
                                        gEdit.doc.status = "зона создана";
                                    } else {
                                        gEdit.doc.status =
                                            "ошибка: " + err;
                                    }
                                }
                                }
                            }
                        }
                        painting = false;
                        gEdit.doc.endBatch();
                    }
                    break;

                default:
                    break;
    }
}

}  // namespace ed
