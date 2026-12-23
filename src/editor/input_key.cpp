#include "editor/input_internal.h"

#include <algorithm>
#include <string>
#include <vector>

#include "core/map.h"
#include "core/rules.h"
#include "core/sprites.h"
#include "editor/document.h"
#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/ui_helpers.h"
#include "editor/ui_shell.h"
#include "editor/operations.h"
#include "render/atlas.h"
#include "render/units.h"

namespace ed {

void handleEditorKeyEvent(const SDL_Event& ev, EditorRuntime& rt) {
    br::MapData& map = gEdit.doc.map;
    br::Content& content = *rt.content;
    br::Rules& rules = *rt.rules;
    br::UnitCatalog& catalog = *rt.catalog;
    br::TileAtlas& atlas = *rt.atlas;
    br::UnitAtlas& unitAtlas = *rt.unitAtlas;
    FileOps& files = *rt.files;
    bool& painting = *rt.painting;
    (void)content;
    (void)rules;
    (void)catalog;
    (void)atlas;
    (void)unitAtlas;
    if (gEdit.textOpen) {
        if (ev.key.key == SDLK_ESCAPE) {
            gEdit.textOpen = false;
            SDL_StopTextInput(rt.window);
            gEdit.doc.status = "ввод отменён";
        } else if (ev.key.key == SDLK_RETURN ||
                   ev.key.key == SDLK_KP_ENTER) {
            std::string err;
            bool ok = false;
            if (gEdit.textTarget == 0 && gEdit.selectedZone >= 0 &&
                gEdit.selectedZone < int(gEdit.doc.mission.zones.size())) {
                br::Zone z = gEdit.doc.mission.zones[std::size_t(
                    gEdit.selectedZone)];
                z.name = gEdit.textBuffer;
                ok = updateZone(gEdit.doc, gEdit.selectedZone, z, &err);
            } else if (gEdit.textTarget == 1 &&
                       gEdit.selectedTrigger >= 0 &&
                       gEdit.selectedTrigger <
                           int(gEdit.doc.mission.triggers.size())) {
                br::Trigger t =
                    gEdit.doc.mission.triggers[std::size_t(
                        gEdit.selectedTrigger)];
                t.name = gEdit.textBuffer;
                ok = updateTrigger(gEdit.doc, gEdit.selectedTrigger, t,
                                   &err);
            } else if (gEdit.textTarget == 2 &&
                       gEdit.selectedTrigger >= 0 &&
                       gEdit.selectedTrigger <
                           int(gEdit.doc.mission.triggers.size())) {
                br::Trigger t =
                    gEdit.doc.mission.triggers[std::size_t(
                        gEdit.selectedTrigger)];
                t.text = gEdit.textBuffer;
                ok = updateTrigger(gEdit.doc, gEdit.selectedTrigger, t,
                                   &err);
            } else {
                err = "объект для ввода больше не выбран";
            }
            if (ok) {
                gEdit.textOpen = false;
                SDL_StopTextInput(rt.window);
                gEdit.doc.status = "текст изменён";
            } else {
                gEdit.textError = err;
            }
        } else if (ev.key.key == SDLK_BACKSPACE) {
            std::string& s = gEdit.textBuffer;
            if (!s.empty()) {
                while (!s.empty() &&
                       (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80)
                    s.pop_back();
                if (!s.empty()) s.pop_back();
            }
        }
        return;
    }
    switch (ev.type) {
                case SDL_EVENT_KEY_DOWN: {
                    const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;
                    const bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
                    const bool alt = (ev.key.mod & SDL_KMOD_ALT) != 0;
                    if (gEdit.resizeOpen) {
                        if (ev.key.key == SDLK_ESCAPE) {
                            gEdit.resizeOpen = false;
                            gEdit.doc.status = "изменение размера отменено";
                        } else if (ev.key.key == SDLK_RETURN ||
                                   ev.key.key == SDLK_KP_ENTER) {
                            std::string err;
                            if (ed::resizeMap(gEdit.doc, gEdit.resizeW,
                                              gEdit.resizeH, 1, &err)) {
                                gEdit.resizeOpen = false;
                                gEdit.doc.status =
                                    "размер карты: " +
                                    std::to_string(gEdit.resizeW) + "x" +
                                    std::to_string(gEdit.resizeH);
                            } else {
                                gEdit.resizeMessage = err;
                            }
                        } else if (ev.key.key == SDLK_LEFT ||
                                   ev.key.key == SDLK_RIGHT ||
                                   ev.key.key == SDLK_UP ||
                                   ev.key.key == SDLK_DOWN) {
                            const int step = shift ? 8 : 1;
                            if (ev.key.key == SDLK_LEFT)
                                gEdit.resizeW -= step;
                            if (ev.key.key == SDLK_RIGHT)
                                gEdit.resizeW += step;
                            if (ev.key.key == SDLK_UP)
                                gEdit.resizeH -= step;
                            if (ev.key.key == SDLK_DOWN)
                                gEdit.resizeH += step;
                            gEdit.resizeW =
                                SDL_clamp(gEdit.resizeW, 8, 256);
                            gEdit.resizeH =
                                SDL_clamp(gEdit.resizeH, 8, 256);
                            gEdit.resizeMessage.clear();
                        } else if (ev.key.key == SDLK_F2) {
                            gEdit.resizeOpen = false;
                            gEdit.doc.status = "изменение размера отменено";
                        }
                        break;
                    }
                    if (ev.key.key == SDLK_F1) {
                        executeTopAction(TopAction::Help, files, content);
                        painting = false;
                        gEdit.selecting = false;
                        gEdit.zoneDrag = false;
                        gEdit.doc.endBatch();
                        gEdit.doc.status = "справка: F1 или Esc — закрыть";
                        break;
                    }
                    if (ev.key.key == SDLK_F2) {
                        gEdit.resizeOpen = true;
                        gEdit.resizeW = int(map.width);
                        gEdit.resizeH = int(map.height);
                        gEdit.resizeMessage.clear();
                        painting = false;
                        gEdit.selecting = false;
                        gEdit.zoneDrag = false;
                        gEdit.doc.endBatch();
                        gEdit.doc.status =
                            "размер карты: стрелки, Enter, Esc";
                        break;
                    }
                    if (ev.key.key == SDLK_F5) {
                        if (shift)
                            gEdit.lockUnits = !gEdit.lockUnits;
                        else
                            gEdit.showUnits = !gEdit.showUnits;
                        gEdit.doc.status =
                            std::string("юниты: ") +
                            (gEdit.lockUnits ? "правка запрещена"
                                             : "правка разрешена") +
                            ", " +
                            (gEdit.showUnits ? "видны" : "скрыты");
                        break;
                    }
                    if (ev.key.key == SDLK_F6) {
                        if (shift)
                            gEdit.lockBuildings = !gEdit.lockBuildings;
                        else
                            gEdit.showBuildings = !gEdit.showBuildings;
                        gEdit.doc.status =
                            std::string("здания: ") +
                            (gEdit.lockBuildings ? "правка запрещена"
                                                 : "правка разрешена") +
                            ", " +
                            (gEdit.showBuildings ? "видны" : "скрыты");
                        break;
                    }
                    if (ev.key.key == SDLK_F7) {
                        if (shift)
                            gEdit.lockTerrain = !gEdit.lockTerrain;
                        else
                            gEdit.showZones = !gEdit.showZones;
                        gEdit.doc.status =
                            std::string("рельеф: ") +
                            (gEdit.lockTerrain ? "правка запрещена"
                                               : "правка разрешена") +
                            ", зоны " +
                            (gEdit.showZones ? "видны" : "скрыты");
                        break;
                    }
                    if (ev.key.key == SDLK_F8) {
                        executeTopAction(TopAction::Problems, files, content);
                        painting = false;
                        gEdit.selecting = false;
                        gEdit.zoneDrag = false;
                        gEdit.doc.endBatch();
                        gEdit.doc.status =
                            "проблемы: F8 или Esc — закрыть";
                        break;
                    }
                    if (alt && ev.key.key >= SDLK_1 &&
                        ev.key.key <= SDLK_5) {
                        gEdit.mode = static_cast<EditorMode>(
                            ev.key.key - SDLK_1);
                        gEdit.doc.status = editorModeStatus(gEdit.mode);
                        painting = false;
                        gEdit.selecting = false;
                        gEdit.zoneDrag = false;
                        gEdit.doc.endBatch();
                        break;
                    }
                    if (ctrl && ev.key.key >= SDLK_1 &&
                        ev.key.key <= SDLK_4) {
                        const int tab = ev.key.key - SDLK_1;
                        if (tab == 3) {
                            refreshProblems(*rt.content);
                            gEdit.doc.status =
                                "проблемы: F8 или Esc — закрыть";
                        } else {
                            gEdit.rightTab =
                                static_cast<RightTab>(tab);
                            gEdit.doc.status =
                                tab == 0 ? "вкладка Инспектор"
                                : tab == 1 ? "вкладка Палитра"
                                           : "вкладка Слои";
                        }
                        break;
                    }
                    if (files.handleKey(ev.key.key, ctrl, shift)) break;
                    if (ctrl && ev.key.key == SDLK_Z && !shift) {
                        if (gEdit.doc.undo())
                            gEdit.doc.status = "отменено";
                    } else if (ctrl &&
                               ((ev.key.key == SDLK_Z && shift) ||
                                ev.key.key == SDLK_Y)) {
                        if (gEdit.doc.redo())
                            gEdit.doc.status = "повторено";
                    } else if (ctrl && ev.key.key == SDLK_A &&
                               gEdit.mode == 0) {
                        gEdit.hasSelection = true;
                        gEdit.selX0 = 0;
                        gEdit.selY0 = 0;
                        gEdit.selX1 = int(map.width) - 1;
                        gEdit.selY1 = int(map.height) - 1;
                        gEdit.doc.status = "выделена вся карта";
                    } else if (ctrl && ev.key.key == SDLK_C &&
                               gEdit.hasSelection) {
                        gClipboard.w = gEdit.selX1 - gEdit.selX0 + 1;
                        gClipboard.h = gEdit.selY1 - gEdit.selY0 + 1;
                        gClipboard.tiles.resize(
                            std::size_t(gClipboard.w) *
                            std::size_t(gClipboard.h));
                        for (int y = 0; y < gClipboard.h; ++y)
                            for (int x = 0; x < gClipboard.w; ++x)
                                gClipboard.tiles[std::size_t(y) *
                                                     gClipboard.w +
                                                 x] =
                                    map.tile(
                                        std::uint16_t(gEdit.selX0 + x),
                                        std::uint16_t(gEdit.selY0 + y));
                        gEdit.doc.status =
                            "скопировано: " +
                            std::to_string(gClipboard.w) + "x" +
                            std::to_string(gClipboard.h);
                    } else if (ctrl && ev.key.key == SDLK_X &&
                               gEdit.hasSelection && gEdit.mode == 0 &&
                               !gEdit.lockTerrain) {
                        gClipboard.w = gEdit.selX1 - gEdit.selX0 + 1;
                        gClipboard.h = gEdit.selY1 - gEdit.selY0 + 1;
                        gClipboard.tiles.resize(
                            std::size_t(gClipboard.w) *
                            std::size_t(gClipboard.h));
                        for (int y = 0; y < gClipboard.h; ++y)
                            for (int x = 0; x < gClipboard.w; ++x)
                                gClipboard.tiles[std::size_t(y) *
                                                     gClipboard.w +
                                                 x] =
                                    map.tile(
                                        std::uint16_t(gEdit.selX0 + x),
                                        std::uint16_t(gEdit.selY0 + y));
                        std::vector<std::uint16_t> grass(
                            std::size_t(gClipboard.w) *
                                std::size_t(gClipboard.h),
                            1);
                        std::string err;
                        if (ed::pasteTiles(gEdit.doc, gEdit.selX0,
                                           gEdit.selY0, gClipboard.w,
                                           gClipboard.h, grass, &err))
                            gEdit.doc.status = "вырезано";
                        else
                            gEdit.doc.status = "ошибка: " + err;
                    } else if (ctrl && ev.key.key == SDLK_V &&
                               gEdit.mode == 0 && gClipboard.w > 0 &&
                               gCursorX >= 0 && gCursorY >= 0 &&
                               !gEdit.lockTerrain) {
                        std::string err;
                        if (ed::pasteTiles(gEdit.doc, gCursorX, gCursorY,
                                           gClipboard.w, gClipboard.h,
                                           gClipboard.tiles, &err))
                            gEdit.doc.status = "вставлено";
                        else
                            gEdit.doc.status = "ошибка: " + err;
                    } else if (ev.key.key == SDLK_G &&
                               gEdit.mode == 0 && gCursorX >= 0 &&
                               gCursorY >= 0 && !gEdit.lockTerrain) {
                        if (ed::floodFill(gEdit.doc, gCursorX, gCursorY,
                                          gEdit.brush))
                            gEdit.doc.status = "заливка выполнена";
                        else
                            gEdit.doc.status = "ошибка заливки";
                    } else if (gEdit.mode == 1 &&
                               !gEdit.lockUnits &&
                               (ev.key.key == SDLK_I ||
                                ev.key.key == SDLK_O) &&
                               gCursorX >= 0 && gCursorY >= 0) {
                        int level = 0;
                        int direction = 0;
                        bool found = false;
                        for (const br::UnitRecord& u : map.units)
                            if (u.x == gCursorX && u.y == gCursorY) {
                                level = u.level;
                                direction = u.direction;
                                found = true;
                            }
                        if (found) {
                            if (ev.key.key == SDLK_I)
                                level = (level + 1) % 4;
                            else
                                direction = (direction + 1) % 8;
                            std::string err;
                            if (ed::setUnitProperties(
                                    gEdit.doc, gCursorX, gCursorY, level,
                                    direction, &err))
                                gEdit.doc.status =
                                    "юнит: уровень " +
                                    std::to_string(level) +
                                    ", направление " +
                                    std::to_string(direction);
                            else
                                gEdit.doc.status = "ошибка: " + err;
                        } else {
                            gEdit.doc.status = "в клетке нет юнита";
                        }
                    } else if (ev.key.key == SDLK_TAB) {
                        gEdit.mode = static_cast<EditorMode>(
                            (int(gEdit.mode) + 1) % kEditorModeCount);
                        gEdit.doc.status = editorModeStatus(gEdit.mode);
                    } else if (ev.key.key == SDLK_1) {
                        gEdit.unitSide = 0;
                    } else if (ev.key.key == SDLK_2) {
                        gEdit.unitSide = 1;
                    } else if (ev.key.key == SDLK_3) {
                        gEdit.unitSide = 2;
                    } else if (ev.key.key == SDLK_PLUS || ev.key.key == SDLK_EQUALS ||
                               ev.key.key == SDLK_KP_PLUS) {
                        gZoomIdx = zoomUp(gZoomIdx);
                        gCam.zoom = zoomValue(gZoomIdx);
                        clampCamera(gCam, map);
                    } else if (ev.key.key == SDLK_MINUS || ev.key.key == SDLK_KP_MINUS) {
                        gZoomIdx = zoomDown(gZoomIdx);
                        gCam.zoom = zoomValue(gZoomIdx);
                        clampCamera(gCam, map);
                    } else if (ev.key.key == SDLK_F) {
                        // Вписать карту в окно.
                        gZoomIdx = zoomToFit(map);
                        gCam.zoom = zoomValue(gZoomIdx);
                        gCam.x = 0.0f;
                        gCam.y = 0.0f;
                        clampCamera(gCam, map);
                        gEdit.doc.status = "масштаб по окну";
                    } else if (ev.key.key == SDLK_DELETE) {
                        std::string err;
                        if (gEdit.mode == 3 && gEdit.selectedZone >= 0) {
                            if (ed::removeZone(gEdit.doc,
                                               gEdit.selectedZone, &err)) {
                                gEdit.selectedZone = -1;
                                gEdit.doc.status = "зона удалена";
                            } else {
                                gEdit.doc.status = "ошибка: " + err;
                            }
                        } else if (gEdit.mode == 4 &&
                                   gEdit.selectedTrigger >= 0 &&
                                   ed::removeTrigger(gEdit.doc,
                                                     gEdit.selectedTrigger)) {
                            gEdit.selectedTrigger = -1;
                            gEdit.doc.status = "триггер удалён";
                        }
                    } else if (ev.key.key == SDLK_INSERT &&
                               gEdit.mode == 4) {
                        br::Trigger t;
                        t.id = -1;
                        t.name = "Триггер " +
                                 std::to_string(
                                     gEdit.doc.mission.triggers.size() + 1);
                        t.when = br::TriggerWhen::Time;
                        t.ticks = 1500;
                        t.then = br::TriggerThen::Message;
                        t.text = "Новое сообщение";
                        std::string err;
                        const int idx = ed::addTrigger(gEdit.doc, t, &err);
                        if (idx >= 0) {
                            gEdit.selectedTrigger = idx;
                            gEdit.selectedZone = -1;
                            gEdit.doc.status = "триггер добавлен";
                        } else {
                            gEdit.doc.status = "ошибка: " + err;
                        }
                    } else if (gEdit.mode == 3 &&
                               ev.key.key == SDLK_N &&
                               gEdit.selectedZone >= 0 &&
                               gEdit.selectedZone <
                                   int(gEdit.doc.mission.zones.size())) {
                        gEdit.textTarget = 0;
                        gEdit.textTitle = "Имя зоны";
                        gEdit.textBuffer =
                            gEdit.doc.mission.zones[std::size_t(
                                gEdit.selectedZone)].name;
                        gEdit.textError.clear();
                        gEdit.textOpen = true;
                        SDL_StartTextInput(rt.window);
                    } else if (gEdit.mode == 4 &&
                               (ev.key.key == SDLK_N ||
                                ev.key.key == SDLK_M) &&
                               gEdit.selectedTrigger >= 0 &&
                               gEdit.selectedTrigger <
                                   int(gEdit.doc.mission.triggers.size())) {
                        const br::Trigger& tr =
                            gEdit.doc.mission.triggers[std::size_t(
                                gEdit.selectedTrigger)];
                        gEdit.textTarget =
                            ev.key.key == SDLK_N ? 1 : 2;
                        gEdit.textTitle =
                            ev.key.key == SDLK_N ? "Имя триггера"
                                                 : "Текст сообщения";
                        gEdit.textBuffer =
                            ev.key.key == SDLK_N ? tr.name : tr.text;
                        gEdit.textError.clear();
                        gEdit.textOpen = true;
                        SDL_StartTextInput(rt.window);
                    } else if (gEdit.mode == 3 &&
                               ev.key.key == SDLK_R) {
                        if (gEdit.selectedZone >= 0 &&
                            gEdit.selectedZone <
                                int(gEdit.doc.mission.zones.size())) {
                            int side = gEdit.doc.mission.zones[std::size_t(
                                gEdit.selectedZone)].side;
                            side = side >= 3 ? -1 : side + 1;
                            std::string err;
                            if (ed::setZoneSide(gEdit.doc,
                                                gEdit.selectedZone, side,
                                                &err))
                                gEdit.doc.status =
                                    "сторона зоны: " +
                                    std::to_string(side);
                            else
                                gEdit.doc.status = "ошибка: " + err;
                        }
                    } else if (gEdit.mode == 4 &&
                               gEdit.selectedTrigger >= 0 &&
                               gEdit.selectedTrigger <
                                   int(gEdit.doc.mission.triggers.size())) {
                        br::Trigger t = gEdit.doc.mission.triggers[std::size_t(
                            gEdit.selectedTrigger)];
                        bool changed = false;
                        if (ev.key.key == SDLK_Q) {
                            t.when = t.when == br::TriggerWhen::Time
                                         ? br::TriggerWhen::ZoneEntered
                                     : t.when == br::TriggerWhen::ZoneEntered
                                         ? br::TriggerWhen::UnitsInZone
                                         : br::TriggerWhen::Time;
                            if (t.when != br::TriggerWhen::Time &&
                                gEdit.doc.mission.zones.empty()) {
                                t.when = br::TriggerWhen::Time;
                                gEdit.doc.status =
                                    "ошибка: сначала создайте зону";
                            } else if (t.when != br::TriggerWhen::Time &&
                                       t.zone < 0) {
                                t.zone =
                                    gEdit.doc.mission.zones.front().id;
                            }
                            if (t.when == br::TriggerWhen::Time) {
                                if (t.ticks <= 0) t.ticks = 150;
                                t.zone = -1;
                            }
                            changed = true;
                        } else if (ev.key.key == SDLK_E) {
                            t.then = t.then == br::TriggerThen::Message
                                         ? br::TriggerThen::Win
                                     : t.then == br::TriggerThen::Win
                                         ? br::TriggerThen::Lose
                                         : br::TriggerThen::Message;
                            changed = true;
                        } else if (ev.key.key == SDLK_R) {
                            t.side = t.side >= 3 ? -1 : t.side + 1;
                            changed = true;
                        } else if (ev.key.key == SDLK_C) {
                            t.count = t.count >= 9 ? 1 : t.count + 1;
                            changed = true;
                        } else if (ev.key.key == SDLK_T) {
                            t.ticks = t.ticks >= 4500 ? 150 : t.ticks + 150;
                            changed = true;
                        } else if (ev.key.key == SDLK_Z) {
                            std::vector<int> ids;
                            ids.push_back(-1);
                            for (const br::Zone& z :
                                 gEdit.doc.mission.zones)
                                ids.push_back(z.id);
                            int pos = 0;
                            for (int i = 0; i < int(ids.size()); ++i)
                                if (ids[std::size_t(i)] == t.zone) pos = i;
                            t.zone = ids[std::size_t(
                                (pos + 1) % int(ids.size()))];
                            if (t.zone < 0 &&
                                t.when != br::TriggerWhen::Time) {
                                t.zone = ids[std::size_t(
                                    (pos + 2) % int(ids.size()))];
                            }
                            changed = true;
                        }
                        if (changed) {
                            std::string err;
                            if (ed::updateTrigger(
                                    gEdit.doc, gEdit.selectedTrigger, t,
                                    &err)) {
                                gEdit.doc.status = "триггер изменён";
                            } else {
                                gEdit.doc.status = "ошибка: " + err;
                            }
                        }
                    }
                    break;
                }

        default:
            break;
    }
}

void handleEditorTextInputEvent(const SDL_Event& ev, EditorRuntime& rt) {
    (void)rt;
    if (!gEdit.textOpen || !ev.text.text) return;
    for (const char* p = ev.text.text; *p; ++p) {
        if (*p == '\n' || *p == '\r') continue;
        if (gEdit.textBuffer.size() >= 160) break;
        gEdit.textBuffer.push_back(*p);
    }
}

}  // namespace ed
