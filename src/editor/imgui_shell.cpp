// editor/imgui_shell — компактная ImGui-оболочка редактора карт.
#include "editor/imgui_shell.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "core/content.h"
#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/imgui_dialogs.h"
#include "editor/imgui_inspector.h"
#include "editor/layout.h"
#include "editor/minimap.h"
#include "editor/operations.h"
#include "editor/selection.h"
#include "editor/ui_helpers.h"
#include "editor/ui_shell.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include "render/atlas.h"
#include "render/units.h"

namespace ed {

namespace {

bool sInitialized = false;
ImFont* sFontRegular = nullptr;
ImFont* sFontBold = nullptr;

constexpr float kLeftWidth = 148.0f;
constexpr float kRightWidth = 300.0f;
constexpr float kToolbarHeight = 38.0f;
constexpr float kStatusHeight = 24.0f;

const ImVec4 kAccent(0.96f, 0.82f, 0.26f, 1.0f);
const ImVec4 kMuted(0.62f, 0.67f, 0.75f, 1.0f);

constexpr ImGuiWindowFlags kFixedWindow =
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
    ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

ImTextureRef texRef(SDL_Texture* tex) {
    return ImTextureRef(static_cast<ImTextureID>(
        reinterpret_cast<std::uintptr_t>(tex)));
}

bool textureUv(SDL_Texture* tex, const SDL_FRect& src, ImVec2& uv0,
               ImVec2& uv1) {
    float tw = 0.0f;
    float th = 0.0f;
    if (!tex || !SDL_GetTextureSize(tex, &tw, &th) || tw <= 0.0f ||
        th <= 0.0f)
        return false;
    uv0 = ImVec2(src.x / tw, src.y / th);
    uv1 = ImVec2((src.x + src.w) / tw, (src.y + src.h) / th);
    return true;
}

void pushNearestSampler() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImDrawCallback cb = ImGui::GetPlatformIO().DrawCallback_SetSamplerNearest;
    if (cb) dl->AddCallback(cb);
}

void popNearestSampler() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImDrawCallback cb = ImGui::GetPlatformIO().DrawCallback_SetSamplerLinear;
    if (cb) dl->AddCallback(cb);
}

const char* layerName(EditorMode mode) { return editorModeLabel(mode); }

void setMode(EditorMode mode) {
    if (gEdit.mode == mode) return;
    gEdit.mode = mode;
    normalizeToolForMode();
    gEdit.zoneDrag = false;
    gEdit.selecting = false;
    gEdit.doc.status = editorModeStatus(mode);
}

void applyTop(TopAction action, const ImGuiShellDeps& deps) {
    if (!executeTopAction(action, *deps.files, *deps.content))
        gEdit.doc.status = "действие сейчас недоступно";
}

void drawHistoryIcon(ImDrawList* dl, const ImVec2& a, const ImVec2& b,
                     bool redo, ImU32 color) {
    const float cx = (a.x + b.x) * 0.5f;
    const float cy = (a.y + b.y) * 0.5f + 0.5f;
    const auto p = [&](float x, float y) {
        return ImVec2(cx + (redo ? -x : x), cy + y);
    };
    const ImVec2 tail = p(6.5f, 5.5f);
    const ImVec2 c1 = p(7.5f, -4.5f);
    const ImVec2 c2 = p(-1.0f, -6.5f);
    const ImVec2 tip = p(-7.0f, 0.0f);
    dl->PathLineTo(tail);
    dl->PathBezierCubicCurveTo(c1, c2, tip, 20);
    dl->PathStroke(color, ImDrawFlags_None, 2.2f);
    dl->AddLine(tip, p(-2.5f, -2.5f), color, 2.2f);
    dl->AddLine(tip, p(-7.5f, -5.0f), color, 2.2f);
}

bool historyButton(bool redo, bool enabled, const char* tooltip) {
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::Button(redo ? "##redo" : "##undo",
                                       ImVec2(32.0f, 26.0f));
    const bool hovered =
        ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    const ImU32 color = enabled ? IM_COL32(225, 230, 243, 255)
                                : IM_COL32(105, 111, 128, 255);
    drawHistoryIcon(ImGui::GetWindowDrawList(), a, b, redo, color);
    ImGui::EndDisabled();
    if (hovered) ImGui::SetTooltip("%s", tooltip);
    return pressed && enabled;
}

void drawMenuBar(const ImGuiShellDeps& deps) {
    if (!ImGui::BeginMainMenuBar()) return;
    if (ImGui::BeginMenu("Файл")) {
        if (ImGui::MenuItem("Новый")) deps.files->requestNew();
        if (ImGui::MenuItem("Открыть…")) deps.files->requestOpen();
        ImGui::Separator();
        if (ImGui::MenuItem("Сохранить", "Ctrl+S")) applyTop(TopAction::Save, deps);
        if (ImGui::MenuItem("Сохранить как…")) deps.files->requestSaveAs();
        ImGui::Separator();
        if (ImGui::MenuItem("Выход")) deps.files->requestQuit();
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Правка")) {
        if (ImGui::MenuItem("Отменить", "Ctrl+Z", false,
                            topActionEnabled(TopAction::Undo)))
            applyTop(TopAction::Undo, deps);
        if (ImGui::MenuItem("Повторить", "Ctrl+Y", false,
                            topActionEnabled(TopAction::Redo)))
            applyTop(TopAction::Redo, deps);
        ImGui::Separator();
        if (ImGui::MenuItem("Выделить всё", "Ctrl+A")) {
            gEdit.hasSelection = true;
            gEdit.selX0 = 0;
            gEdit.selY0 = 0;
            gEdit.selX1 = int(gEdit.doc.map.width) - 1;
            gEdit.selY1 = int(gEdit.doc.map.height) - 1;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Вид")) {
        if (ImGui::MenuItem("Свойства")) gEdit.rightTab = RightTab::Inspector;
        if (ImGui::MenuItem("Слои")) gEdit.rightTab = RightTab::Layers;
        if (ImGui::MenuItem("Палитра")) gEdit.rightTab = RightTab::Palette;
        if (ImGui::MenuItem("Проблемы")) gEdit.rightTab = RightTab::Problems;
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Карта")) {
        if (ImGui::MenuItem("Размер карты…", "F2")) {
            gEdit.resizeOpen = true;
            gEdit.resizeW = int(gEdit.doc.map.width);
            gEdit.resizeH = int(gEdit.doc.map.height);
            gEdit.resizeMessage.clear();
        }
        if (ImGui::BeginMenu("Набор тайлов")) {
            const br::json::Value* nameValue = gTileset.find("name");
            const std::string current =
                nameValue ? nameValue->asString() : std::string();
            for (int i = 0; i < kTilesetCount; ++i)
                if (ImGui::MenuItem(kTilesets[i].name, nullptr,
                                    current == kTilesets[i].name))
                    gPendingTileset = kTilesets[i].id;
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Миссия")) {
        if (ImGui::MenuItem("Редактор сценария", nullptr,
                            &gEdit.scenarioOpen)) {
            if (gEdit.scenarioOpen) {
                gEdit.mode = ModeTriggers;
                normalizeToolForMode();
                gEdit.showZones = true;
                gEdit.rightTab = RightTab::Inspector;
                gEdit.doc.status = "редактор сценария";
            }
        }
        if (ImGui::MenuItem("Проверить карту", "F8"))
            applyTop(TopAction::Problems, deps);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Справка")) {
        if (ImGui::MenuItem("Горячие клавиши", "F1"))
            applyTop(TopAction::Help, deps);
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void drawToolbar(const ImGuiShellDeps& deps, float y) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, y));
    ImGui::SetNextWindowSize(ImVec2(float(kCanvasWidth), kToolbarHeight));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
    if (ImGui::Begin("##toolbar", nullptr, kFixedWindow | ImGuiWindowFlags_NoScrollbar)) {
        const ImVec2 btn(116.0f, 26.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.42f, 0.62f, 1.0f));
        if (ImGui::Button("Сохранить", btn)) applyTop(TopAction::Save, deps);
        ImGui::PopStyleColor();
        ImGui::SameLine();
        if (ImGui::Button("Проверить", ImVec2(112.0f, 26.0f)))
            applyTop(TopAction::Problems, deps);
        ImGui::SameLine();
        if (ImGui::Button("Справка", ImVec2(100.0f, 26.0f)))
            applyTop(TopAction::Help, deps);
        ImGui::SameLine();
        const std::string file = gEdit.doc.mapPath.empty()
            ? std::string("без файла")
            : gEdit.doc.mapPath;
        ImGui::TextColored(kMuted, "%s%s", file.c_str(),
                           gEdit.doc.dirty ? "  • изменено" : "");
        const float rightWidth =
            32.0f * 2.0f + ImGui::GetStyle().ItemSpacing.x;
        ImGui::SameLine(ImGui::GetWindowWidth() -
                        ImGui::GetStyle().WindowPadding.x - rightWidth);
        if (historyButton(false, topActionEnabled(TopAction::Undo),
                          "Отменить (Ctrl+Z)"))
            applyTop(TopAction::Undo, deps);
        ImGui::SameLine();
        if (historyButton(true, topActionEnabled(TopAction::Redo),
                          "Повторить (Ctrl+Y)"))
            applyTop(TopAction::Redo, deps);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

bool toolButton(const char* label, bool active, bool enabled = true) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button,
                              ImVec4(0.24f, 0.35f, 0.50f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
    }
    if (!enabled) ImGui::BeginDisabled();
    const bool clicked = ImGui::Button(label, ImVec2(-FLT_MIN, 34.0f));
    if (!enabled) ImGui::EndDisabled();
    if (active) {
        ImGui::PopStyleColor(2);
    }
    return clicked && enabled;
}

void drawLeftRail(float top, float height) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, top));
    ImGui::SetNextWindowSize(ImVec2(kLeftWidth, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
    if (ImGui::Begin("##left_rail", nullptr, kFixedWindow)) {
        ImGui::TextColored(kMuted, "ИНСТРУМЕНТЫ");
        if (gEdit.mode == ModeTerrain) {
            if (toolButton("Выбор", gEdit.terrainTool == TerrainTool::Select)) {
                gEdit.terrainTool = TerrainTool::Select;
                gEdit.doc.status = "инструмент: выбор";
            }
            if (toolButton("Кисть", gEdit.terrainTool == TerrainTool::Brush)) {
                gEdit.terrainTool = TerrainTool::Brush;
                gEdit.doc.status = "инструмент: кисть";
            }
            if (toolButton("Заливка", gEdit.terrainTool == TerrainTool::Fill)) {
                gEdit.terrainTool = TerrainTool::Fill;
                gEdit.doc.status = "инструмент: заливка";
            }
            if (toolButton("Пипетка", gEdit.terrainTool == TerrainTool::Pick)) {
                gEdit.terrainTool = TerrainTool::Pick;
                gEdit.doc.status = "инструмент: пипетка";
            }
            toolButton("Подставить", false, false);
        } else if (gEdit.mode == ModeUnits || gEdit.mode == ModeBuildings) {
            if (toolButton("Выбор",
                           gEdit.terrainTool == TerrainTool::Select)) {
                gEdit.terrainTool = TerrainTool::Select;
                gEdit.doc.status = "инструмент: выбор объекта";
            }
            toolButton("Кисть", false, false);
            toolButton("Заливка", false, false);
            toolButton("Пипетка", false, false);
            if (toolButton("Подставить",
                           gEdit.terrainTool == TerrainTool::Place)) {
                gEdit.terrainTool = TerrainTool::Place;
                gEdit.doc.status = "ЛКМ по карте ставит объект";
            }
        } else {
            if (toolButton("Выбор", true)) {
                gEdit.doc.status = "выбор объектов активного слоя";
            }
            toolButton("Кисть", false, false);
            toolButton("Заливка", false, false);
            toolButton("Пипетка", false, false);
            toolButton("Подставить", false, false);
        }
        ImGui::Spacing();
        const bool canDelete = canDeleteCurrentSelection();
        if (canDelete) {
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(0.39f, 0.19f, 0.20f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border,
                                  ImVec4(0.85f, 0.36f, 0.32f, 1.0f));
        }
        ImGui::BeginDisabled(!canDelete);
        if (ImGui::Button("Удалить", ImVec2(-FLT_MIN, 30.0f)))
            deleteSelectedObject();
        ImGui::EndDisabled();
        if (canDelete) ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Удалить выбранный объект (Del)");
        ImGui::Separator();
        ImGui::TextColored(kMuted, "АКТИВНЫЙ СЛОЙ");
        const char* layers[5] = {"Местность", "Юниты", "Здания", "Зоны",
                                 "Триггеры"};
        int mode = int(gEdit.mode);
        if (ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::Combo("##active_layer", &mode, layers, 5))
            setMode(static_cast<EditorMode>(mode));
        ImGui::Spacing();
        ImGui::TextWrapped("F1 — все горячие клавиши");
        ImGui::TextWrapped("ПКМ по объекту — действия");
    }
    ImGui::End();
    ImGui::PopStyleVar();
}


void drawTilePalette(const ImGuiShellDeps& deps) {
    if (!deps.atlas || !deps.atlas->texture()) return;
    SDL_Texture* tex = deps.atlas->texture();
    if (ImGui::BeginTable("##tile_grid", 5,
                          ImGuiTableFlags_NoSavedSettings)) {
        for (int tile : gValidTiles) {
            const SDL_FRect src = deps.atlas->srcRect(tile);
            ImVec2 uv0;
            ImVec2 uv1;
            if (!textureUv(tex, src, uv0, uv1)) continue;
            ImGui::TableNextColumn();
            ImGui::PushID(tile);
            if (tile == gEdit.brush)
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(0.34f, 0.30f, 0.12f, 1.0f));
            pushNearestSampler();
            const bool picked = ImGui::ImageButton(
                "##tile", texRef(tex), ImVec2(36.0f, 36.0f), uv0, uv1);
            popNearestSampler();
            if (picked) {
                gEdit.brush = tile;
                gEdit.doc.status = "тайл: " + std::to_string(tile);
            }
            if (tile == gEdit.brush) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Тайл %d", tile);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

void drawUnitPalette(const ImGuiShellDeps& deps) {
    if (!deps.unitAtlas || !deps.catalog) return;
    SDL_Texture* tex = deps.unitAtlas->texture(gEdit.unitSide);
    if (!tex) return;
    if (ImGui::BeginTable("##unit_grid", 5,
                          ImGuiTableFlags_NoSavedSettings)) {
        for (const br::UnitSprite& us : deps.catalog->units) {
            const SDL_FRect src = deps.unitAtlas->srcRect(us.id, 0);
            ImVec2 uv0;
            ImVec2 uv1;
            if (!textureUv(tex, src, uv0, uv1)) continue;
            ImGui::TableNextColumn();
            ImGui::PushID(us.id);
            if (us.id == gEdit.unitType)
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(0.34f, 0.30f, 0.12f, 1.0f));
            pushNearestSampler();
            const bool picked = ImGui::ImageButton(
                "##unit", texRef(tex), ImVec2(36.0f, 36.0f), uv0, uv1);
            popNearestSampler();
            if (picked) {
                gEdit.unitType = us.id;
                gEdit.doc.status = "юнит: " + us.name;
            }
            if (us.id == gEdit.unitType) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s (id %d)", us.name.c_str(), us.id);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

void drawBuildingPalette(const ImGuiShellDeps& deps) {
    if (!deps.atlas || !deps.atlas->texture()) return;
    SDL_Texture* tex = deps.atlas->texture();
    if (ImGui::BeginTable("##building_grid", 5,
                          ImGuiTableFlags_NoSavedSettings)) {
        for (int b = 0; b < int(gBuildings.size()); ++b) {
            const BuildingBrush& brush = gBuildings[std::size_t(b)];
            const SDL_FRect src = deps.atlas->srcRect(brush.center);
            ImVec2 uv0;
            ImVec2 uv1;
            if (!textureUv(tex, src, uv0, uv1)) continue;
            ImGui::TableNextColumn();
            ImGui::PushID(b);
            if (b == gEdit.buildType)
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(0.34f, 0.30f, 0.12f, 1.0f));
            pushNearestSampler();
            const bool picked = ImGui::ImageButton(
                "##building", texRef(tex), ImVec2(36.0f, 36.0f), uv0, uv1);
            popNearestSampler();
            if (picked) {
                gEdit.buildType = b;
                gEdit.doc.status = "здание: " + brush.name;
            }
            if (b == gEdit.buildType) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s (%dx%d)", brush.name.c_str(),
                                  brush.size, brush.size);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
}

void drawZonesPalette() {
    const auto& zones = gEdit.doc.mission.zones;
    if (zones.empty()) ImGui::TextColored(kMuted, "Зон пока нет.");
    for (int i = 0; i < int(zones.size()); ++i) {
        const br::Zone& z = zones[std::size_t(i)];
        std::string label = "Зона " + std::to_string(z.id);
        if (!z.name.empty()) label += " — " + z.name;
        if (ImGui::Selectable(label.c_str(), gEdit.selectedZone == i)) {
            gEdit.selectedZone = i;
            gEdit.selectedTrigger = -1;
            gEdit.doc.status = "выбрана зона " + std::to_string(z.id);
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%d,%d  %dx%d", z.x, z.y, z.w, z.h);
    }
}

void selectTriggerForEditing(int idx) {
    gEdit.selectedTrigger = idx;
    gEdit.selectedZone = -1;
    gEdit.rightTab = RightTab::Inspector;
    if (idx >= 0 && idx < int(gEdit.doc.mission.triggers.size()))
        gEdit.doc.status = "выбран триггер " +
            std::to_string(gEdit.doc.mission.triggers[
                std::size_t(idx)].id);
}

void addDefaultTrigger() {
    br::Trigger t;
    t.when = br::TriggerWhen::Time;
    t.ticks = 1500;
    t.then = br::TriggerThen::Message;
    t.text = "Новое сообщение";
    std::string err;
    const int idx = addTrigger(gEdit.doc, t, &err);
    if (idx >= 0) {
        selectTriggerForEditing(idx);
        gEdit.doc.status = "триггер добавлен";
    } else {
        gEdit.doc.status = "ошибка: " + err;
    }
}

void drawTriggersPalette() {
    const auto& triggers = gEdit.doc.mission.triggers;
    if (ImGui::Button("Новый триггер", ImVec2(-FLT_MIN, 28.0f)))
        addDefaultTrigger();
    ImGui::Separator();
    if (triggers.empty()) ImGui::TextColored(kMuted, "Триггеров пока нет.");
    for (int i = 0; i < int(triggers.size()); ++i) {
        const br::Trigger& t = triggers[std::size_t(i)];
        std::string label = "Триггер " + std::to_string(t.id);
        if (!t.name.empty()) label += " — " + t.name;
        if (ImGui::Selectable(label.c_str(),
                              gEdit.selectedTrigger == i)) {
            selectTriggerForEditing(i);
        }
    }
}

void drawScenarioPanel(const ImGuiShellDeps& deps) {
    if (!gEdit.scenarioOpen || !deps.content) return;
    ImGui::SetNextWindowSize(ImVec2(440.0f, 500.0f),
                             ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(
        ImVec2(gEdit.viewX + 12.0f, gEdit.viewY + 12.0f),
        ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Сценарий миссии", &gEdit.scenarioOpen,
                     ImGuiWindowFlags_NoSavedSettings)) {
        auto& mission = gEdit.doc.mission;
        auto& triggers = mission.triggers;
        if (gEdit.selectedTrigger >= int(triggers.size()))
            gEdit.selectedTrigger = -1;
        ImGui::Text("Зон: %d, триггеров: %d",
                    int(mission.zones.size()), int(triggers.size()));
        ImGui::Checkbox("Показывать зоны и связи на карте",
                        &gEdit.showZones);
        if (ImGui::Button("Новый триггер", ImVec2(132.0f, 28.0f)))
            addDefaultTrigger();
        ImGui::SameLine();
        const bool hasSel =
            gEdit.selectedTrigger >= 0 &&
            gEdit.selectedTrigger < int(triggers.size());
        ImGui::BeginDisabled(!hasSel);
        if (ImGui::Button("Копия", ImVec2(72.0f, 28.0f))) {
            std::string err;
            const int idx =
                duplicateTrigger(gEdit.doc, gEdit.selectedTrigger, &err);
            if (idx >= 0) {
                selectTriggerForEditing(idx);
                gEdit.doc.status = "триггер скопирован";
            } else {
                gEdit.doc.status = "ошибка: " + err;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Удалить", ImVec2(92.0f, 28.0f))) {
            const int idx = gEdit.selectedTrigger;
            if (removeTrigger(gEdit.doc, idx)) {
                gEdit.selectedTrigger = std::min(
                    idx, int(gEdit.doc.mission.triggers.size()) - 1);
                gEdit.selectedZone = -1;
                gEdit.doc.status = "триггер удалён";
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Проверить", ImVec2(94.0f, 28.0f)))
            refreshProblems(*deps.content);
        ImGui::Separator();
        ImGui::TextColored(kMuted, "СПИСОК: УСЛОВИЕ -> ДЕЙСТВИЕ");
        if (ImGui::BeginChild("##scenario_trigger_list",
                              ImVec2(0.0f, 170.0f), true)) {
            if (triggers.empty())
                ImGui::TextWrapped(
                    "Триггеров пока нет. Нажмите «Новый триггер».");
            for (int i = 0; i < int(triggers.size()); ++i) {
                const br::Trigger& t = triggers[std::size_t(i)];
                std::string label = "Т" + std::to_string(t.id);
                if (!t.name.empty()) label += " · " + t.name;
                label += " : " + triggerSummary(t);
                if (triggerReadOnly(t)) label += " [только чтение]";
                if (ImGui::Selectable(label.c_str(),
                                      gEdit.selectedTrigger == i))
                    selectTriggerForEditing(i);
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        const bool selected =
            gEdit.selectedTrigger >= 0 &&
            gEdit.selectedTrigger < int(triggers.size());
        if (selected) {
            const br::Trigger& t =
                triggers[std::size_t(gEdit.selectedTrigger)];
            ImGui::TextColored(kAccent, "ВЫБРАННЫЙ ТРИГГЕР");
            ImGui::Text("id: %d", t.id);
            ImGui::TextWrapped("Условие: %s",
                               triggerConditionText(t).c_str());
            ImGui::TextWrapped("Действие: %s",
                               triggerActionText(t).c_str());
            ImGui::Text("Зона: %d  Сторона: %d  Юнитов: %d  Тики: %d",
                        t.zone, t.side, t.count, t.ticks);
            if (t.then == br::TriggerThen::Message && !t.text.empty())
                ImGui::TextWrapped("Текст: %s", t.text.c_str());
            if (triggerReadOnly(t))
                ImGui::TextColored(ImVec4(1.0f, 0.72f, 0.35f, 1.0f),
                                   "Неизвестный тип: только чтение.");
            if (ImGui::Button("Редактировать в «Свойствах»",
                              ImVec2(230.0f, 26.0f))) {
                gEdit.rightTab = RightTab::Inspector;
                gEdit.mode = ModeTriggers;
                normalizeToolForMode();
                gEdit.doc.status = "свойства триггера";
            }
        } else {
            ImGui::TextColored(
                kMuted,
                "Выберите триггер в списке или на карте.");
        }
        ImGui::Separator();
        const std::vector<ValidationIssue> issues =
            validateScenario(mission, gEdit.doc.map);
        int errors = 0;
        int warnings = 0;
        for (const ValidationIssue& issue : issues) {
            if (issue.error) ++errors;
            else ++warnings;
        }
        if (errors == 0 && warnings == 0) {
            ImGui::TextColored(kMuted,
                               "Проверка сценария: замечаний нет.");
        } else {
            if (errors)
                ImGui::TextColored(
                    ImVec4(1.0f, 0.44f, 0.38f, 1.0f),
                    "Ошибки: %d — сохранение заблокировано.", errors);
            if (warnings)
                ImGui::TextColored(
                    ImVec4(0.96f, 0.82f, 0.26f, 1.0f),
                    "Предупреждения: %d", warnings);
        }
        int shown = 0;
        for (const ValidationIssue& issue : issues) {
            if (shown >= 6) {
                ImGui::TextColored(kMuted, "… ещё %d",
                                   int(issues.size()) - shown);
                break;
            }
            ImGui::PushStyleColor(
                ImGuiCol_Text,
                issue.error ? ImVec4(1.0f, 0.44f, 0.38f, 1.0f)
                            : ImVec4(0.96f, 0.82f, 0.26f, 1.0f));
            ImGui::TextWrapped("%s%s",
                               issue.error ? "ОШИБКА: " : "! ",
                               issue.text.c_str());
            ImGui::PopStyleColor();
            ++shown;
        }
    }
    ImGui::End();
}

void drawPalette(const ImGuiShellDeps& deps) {
    if (gEdit.mode == ModeZones || gEdit.mode == ModeTriggers) {
        if (gEdit.mode == ModeZones) drawZonesPalette();
        else drawTriggersPalette();
        return;
    }
    if (ImGui::BeginChild("##palette_scroll", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_Borders)) {
        if (gEdit.mode == ModeTerrain) drawTilePalette(deps);
        else if (gEdit.mode == ModeUnits) drawUnitPalette(deps);
        else drawBuildingPalette(deps);
    }
    ImGui::EndChild();
}

void drawLayers() {
    ImGui::TextColored(kMuted, "АКТИВНЫЙ СЛОЙ");
    for (int i = 0; i < kEditorModeCount; ++i) {
        const EditorMode mode = static_cast<EditorMode>(i);
        if (ImGui::Selectable(editorModeLabel(mode), gEdit.mode == mode))
            setMode(mode);
    }
    ImGui::Separator();
    ImGui::TextColored(kMuted, "ВИДИМОСТЬ И ПРАВКА");
    ImGui::Checkbox("Юниты видны", &gEdit.showUnits);
    ImGui::Checkbox("Здания видны", &gEdit.showBuildings);
    ImGui::Checkbox("Зоны видны", &gEdit.showZones);
    ImGui::Separator();
    ImGui::Checkbox("Запретить правку рельефа", &gEdit.lockTerrain);
    ImGui::Checkbox("Запретить правку юнитов", &gEdit.lockUnits);
    ImGui::Checkbox("Запретить правку зданий", &gEdit.lockBuildings);
    ImGui::TextColored(kMuted, "F5/F6/F7 — видимость, Shift+F5/F6/F7 — блокировка.");
}

void drawProblems(const ImGuiShellDeps& deps) {
    if (ImGui::Button("Проверить карту", ImVec2(-FLT_MIN, 30.0f)))
        refreshProblems(*deps.content);
    ImGui::Separator();
    if (gEdit.problems.empty()) {
        ImGui::TextWrapped("Список пуст. Нажмите «Проверить карту».");
    } else {
        for (const std::string& issue : gEdit.problems) {
            if (issue.rfind("ОШИБКА", 0) == 0)
                ImGui::TextColored(ImVec4(1.0f, 0.44f, 0.38f, 1.0f), "%s",
                                   issue.c_str());
            else
                ImGui::TextWrapped("%s", issue.c_str());
        }
    }
}

void drawDockMinimap(float width) {
    const br::MapData& map = gEdit.doc.map;
    const float maxSide = std::min(184.0f, width);
    const float aspect = map.height > 0
        ? float(map.width) / float(map.height) : 1.0f;
    const float w = aspect >= 1.0f ? maxSide : maxSide * aspect;
    const float h = aspect >= 1.0f ? maxSide / aspect : maxSide;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (width - w) * 0.5f);
    ImGui::InvisibleButton("##minimap", ImVec2(w, h),
                           ImGuiButtonFlags_MouseButtonLeft);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImVec2 a = ImGui::GetItemRectMin();
    const ImVec2 b = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    SDL_Texture* tex = minimapTexture();
    if (tex) {
        dl->AddImage(texRef(tex), a, b);
    } else {
        dl->AddRectFilled(a, b, IM_COL32(15, 17, 24, 255));
        dl->AddText(ImVec2(a.x + 8.0f, a.y + 8.0f), IM_COL32(160, 170, 185, 255),
                    "нет миникарты");
    }
    dl->AddRect(a, b, IM_COL32(220, 185, 75, 255));

    const float scale = float(gCam.zoom) * float(br::kTileSide);
    if (scale > 0.0f && map.width > 0 && map.height > 0) {
        const float vx0 = std::clamp(gCam.x / scale / float(map.width),
                                     0.0f, 1.0f);
        const float vy0 = std::clamp(gCam.y / scale / float(map.height),
                                     0.0f, 1.0f);
        const float vx1 = std::clamp(
            (gCam.x + gEdit.viewW) / scale / float(map.width), 0.0f, 1.0f);
        const float vy1 = std::clamp(
            (gCam.y + gEdit.viewH) / scale / float(map.height), 0.0f, 1.0f);
        const ImVec2 va(a.x + vx0 * w, a.y + vy0 * h);
        const ImVec2 vb(a.x + std::max(vx1, vx0) * w,
                        a.y + std::max(vy1, vy0) * h);
        dl->AddRect(va, vb, IM_COL32(255, 225, 70, 255), 0.0f, 0, 1.8f);
    }
    if (hovered || active)
        dl->AddRect(ImVec2(a.x - 1.0f, a.y - 1.0f),
                    ImVec2(b.x + 1.0f, b.y + 1.0f),
                    hovered ? IM_COL32(255, 240, 180, 255)
                            : IM_COL32(95, 169, 255, 255));
    if (active) {
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        minimapCenterNormalized((mouse.x - a.x) / std::max(1.0f, w),
                                (mouse.y - a.y) / std::max(1.0f, h), map);
        gEdit.doc.status = "камера: миникарта";
    }
}

void drawRightDock(const ImGuiShellDeps& deps, float top, float height) {
    ImGui::SetNextWindowPos(ImVec2(float(kCanvasWidth) - kRightWidth, top));
    ImGui::SetNextWindowSize(ImVec2(kRightWidth, height));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    if (ImGui::Begin("##right_dock", nullptr, kFixedWindow)) {
        struct TabInfo { RightTab tab; const char* label; };
        const TabInfo tabs[] = {
            {RightTab::Inspector, "Свойства"},
            {RightTab::Layers, "Слои"},
            {RightTab::Palette, "Палитра"},
            {RightTab::Problems, "Проблемы"}};
        for (int i = 0; i < 4; ++i) {
            const bool active = gEdit.rightTab == tabs[i].tab;
            if (active) {
                ImGui::PushStyleColor(ImGuiCol_Button,
                                      ImVec4(0.25f, 0.30f, 0.40f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
            }
            if (ImGui::Button(tabs[i].label, ImVec2(0.0f, 28.0f)))
                gEdit.rightTab = tabs[i].tab;
            if (active) ImGui::PopStyleColor(2);
            if (i < 3) ImGui::SameLine();
        }
        ImGui::Separator();
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        const br::MapData& map = gEdit.doc.map;
        const float aspect = map.height > 0
            ? float(map.width) / float(map.height) : 1.0f;
        const float maxSide = std::min(184.0f, avail.x);
        const float mapH = aspect >= 1.0f ? maxSide / aspect : maxSide;
        const float blockH = ImGui::GetTextLineHeight() + 6.0f + mapH + 8.0f;
        const float contentH = std::max(80.0f, avail.y - blockH);
        if (ImGui::BeginChild("##tab_content", ImVec2(0.0f, contentH), false)) {
            switch (gEdit.rightTab) {
                case RightTab::Inspector: drawInspectorDock(deps); break;
                case RightTab::Layers: drawLayers(); break;
                case RightTab::Palette: drawPalette(deps); break;
                case RightTab::Problems: drawProblems(deps); break;
            }
        }
        ImGui::EndChild();
        ImGui::Separator();
        ImGui::TextColored(kMuted, "КАРТА");
        drawDockMinimap(avail.x);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawStatusBar(float y) {
    ImGui::SetNextWindowPos(ImVec2(0.0f, y));
    ImGui::SetNextWindowSize(ImVec2(float(kCanvasWidth), kStatusHeight));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 4.0f));
    if (ImGui::Begin("##status_bar", nullptr,
                     kFixedWindow | ImGuiWindowFlags_NoScrollbar)) {
        const char* tool = "—";
        if (gEdit.mode == ModeTerrain) {
            tool = gEdit.terrainTool == TerrainTool::Brush ? "Кисть"
                 : gEdit.terrainTool == TerrainTool::Fill ? "Заливка"
                 : gEdit.terrainTool == TerrainTool::Pick ? "Пипетка"
                                                           : "Выбор";
        } else if (gEdit.mode == ModeUnits || gEdit.mode == ModeBuildings) {
            tool = gEdit.terrainTool == TerrainTool::Select ? "Выбор" : "Подставить";
        } else {
            tool = "Выбор";
        }
        ImGui::Text("X: %d  Y: %d   |   Масштаб: %d%%   |   Слой: %s   |   "
                    "Инструмент: %s",
                    gCursorX, gCursorY, zoomValue(gZoomIdx) * 100,
                    layerName(gEdit.mode), tool);
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "   |   %s", gEdit.doc.status.c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

}  // namespace

bool initImguiShell(SDL_Window* window, SDL_Renderer* renderer) {
    if (sInitialized) return true;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(10.0f, 8.0f);
    style.FramePadding = ImVec2(8.0f, 5.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ItemInnerSpacing = ImVec2(6.0f, 4.0f);
    style.WindowRounding = 0.0f;
    style.ChildRounding = 4.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 4.0f;
    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.145f, 0.157f, 0.196f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.12f, 0.13f, 0.17f, 1.0f);
    style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.09f, 0.10f, 0.13f, 1.0f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.17f, 0.20f, 0.26f, 1.0f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.24f, 0.31f, 0.40f, 1.0f);
    style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.29f, 0.40f, 0.54f, 1.0f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.26f, 0.29f, 0.36f, 1.0f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.12f, 0.14f, 0.18f, 1.0f);
    style.Colors[ImGuiCol_Header] = ImVec4(0.25f, 0.35f, 0.50f, 1.0f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.30f, 0.42f, 0.60f, 1.0f);
    style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.34f, 0.48f, 0.68f, 1.0f);
    style.Colors[ImGuiCol_Text] = ImVec4(0.91f, 0.92f, 0.96f, 1.0f);
    style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.55f, 0.58f, 0.65f, 1.0f);
    style.Colors[ImGuiCol_CheckMark] = ImVec4(0.96f, 0.82f, 0.26f, 1.0f);

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;
    const ImWchar* ranges = io.Fonts->GetGlyphRangesCyrillic();
    sFontRegular = io.Fonts->AddFontFromFileTTF(
        "assets/fonts/PTSans-Regular.ttf", 16.0f, &cfg, ranges);
    sFontBold = io.Fonts->AddFontFromFileTTF(
        "assets/fonts/PTSans-Bold.ttf", 16.0f, &cfg, ranges);
    if (!sFontRegular) {
        sFontRegular = io.Fonts->AddFontDefault();
        std::printf("imgui: PT Sans не загружен, используется шрифт по умолчанию\n");
    }
    if (!sFontBold) sFontBold = sFontRegular;
    io.FontDefault = sFontRegular;

    if (!ImGui_ImplSDL3_InitForSDLRenderer(window, renderer) ||
        !ImGui_ImplSDLRenderer3_Init(renderer)) {
        std::printf("imgui: backend не инициализирован\n");
        ImGui::DestroyContext();
        return false;
    }
    sInitialized = true;
    gEdit.viewX = kLeftWidth;
    gEdit.viewY = 62.0f;
    gEdit.viewW = float(kCanvasWidth) - kLeftWidth - kRightWidth;
    gEdit.viewH = float(kCanvasHeight) - 62.0f - kStatusHeight;
    gCam.viewW = gEdit.viewW;
    gCam.viewH = gEdit.viewH;
    return true;
}

void shutdownImguiShell() {
    if (!sInitialized) return;
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    sInitialized = false;
    sFontRegular = nullptr;
    sFontBold = nullptr;
}

bool imguiShellProcessEvent(const SDL_Event* ev) {
    return sInitialized && ImGui_ImplSDL3_ProcessEvent(ev);
}

bool imguiShellWantsMouse() {
    return sInitialized && ImGui::GetIO().WantCaptureMouse;
}

bool imguiShellWantsTextInput() {
    return sInitialized && ImGui::GetIO().WantTextInput;
}

void beginImguiShellFrame() {
    if (!sInitialized) return;
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::GetIO().DisplaySize = ImVec2(float(kCanvasWidth), float(kCanvasHeight));
    ImGui::NewFrame();
}

void drawImguiShell(const ImGuiShellDeps& deps) {
    if (!sInitialized || !deps.files || !deps.content) return;
    normalizeToolForMode();
    if (gEdit.helpOpen || gEdit.resizeOpen || gEdit.textOpen ||
        deps.files->modalOpen()) {
        drawImguiModals(deps);
        return;
    }
    if (deps.atlas && deps.renderer)
        prepareMinimap(deps.renderer, *deps.atlas, gEdit.doc.map);
    drawMenuBar(deps);
    const float top = ImGui::GetFrameHeight() + kToolbarHeight;
    drawToolbar(deps, ImGui::GetFrameHeight());
    gEdit.viewX = kLeftWidth;
    gEdit.viewY = top;
    gEdit.viewW = float(kCanvasWidth) - kLeftWidth - kRightWidth;
    gEdit.viewH = float(kCanvasHeight) - top - kStatusHeight;
    gCam.viewW = gEdit.viewW;
    gCam.viewH = gEdit.viewH;
    drawLeftRail(top, gEdit.viewH);
    drawRightDock(deps, top, gEdit.viewH);
    drawScenarioPanel(deps);
    drawStatusBar(float(kCanvasHeight) - kStatusHeight);
}

void renderImguiShell(SDL_Renderer* ren) {
    if (!sInitialized) return;
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren);
}

}  // namespace ed
