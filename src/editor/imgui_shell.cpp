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
#include "editor/layout.h"
#include "editor/operations.h"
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
const ImVec4 kAccentBlue(0.38f, 0.66f, 1.0f, 1.0f);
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

void copyText(char* dst, std::size_t cap, const std::string& text) {
    if (!dst || cap == 0) return;
    std::snprintf(dst, cap, "%s", text.c_str());
}

const char* layerName(EditorMode mode) { return editorModeLabel(mode); }

void setMode(EditorMode mode) {
    if (gEdit.mode == mode) return;
    gEdit.mode = mode;
    gEdit.zoneDrag = false;
    gEdit.selecting = false;
    gEdit.doc.status = editorModeStatus(mode);
}

void applyTop(TopAction action, const ImGuiShellDeps& deps) {
    if (!executeTopAction(action, *deps.files, *deps.content))
        gEdit.doc.status = "действие сейчас недоступно";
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
        ImGui::BeginDisabled(!topActionEnabled(TopAction::Undo));
        if (ImGui::Button("Отменить", ImVec2(104.0f, 26.0f)))
            applyTop(TopAction::Undo, deps);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!topActionEnabled(TopAction::Redo));
        if (ImGui::Button("Повторить", ImVec2(104.0f, 26.0f)))
            applyTop(TopAction::Redo, deps);
        ImGui::EndDisabled();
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
            toolButton("Выбор", false, false);
            toolButton("Кисть", false, false);
            toolButton("Заливка", false, false);
            toolButton("Пипетка", false, false);
            if (toolButton("Подставить", true)) {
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

void drawTilePreview(const ImGuiShellDeps& deps, int tile, float size) {
    if (!deps.atlas || !deps.atlas->texture()) return;
    const SDL_FRect src = deps.atlas->srcRect(tile);
    ImVec2 uv0;
    ImVec2 uv1;
    if (!textureUv(deps.atlas->texture(), src, uv0, uv1)) return;
    ImGui::Image(texRef(deps.atlas->texture()), ImVec2(size, size), uv0, uv1);
}

struct ZoneDraft {
    int index = -1;
    bool dirty = false;
    char name[128]{};
    int x = 0;
    int y = 0;
    int w = 1;
    int h = 1;
    int side = -1;
    std::string error;
};

ZoneDraft sZoneDraft;

void loadZoneDraft(const br::Zone& z, int index) {
    copyText(sZoneDraft.name, sizeof(sZoneDraft.name), z.name);
    sZoneDraft.index = index;
    sZoneDraft.x = z.x;
    sZoneDraft.y = z.y;
    sZoneDraft.w = z.w;
    sZoneDraft.h = z.h;
    sZoneDraft.side = z.side;
    sZoneDraft.dirty = false;
    sZoneDraft.error.clear();
}

void drawZoneInspector() {
    const auto& zones = gEdit.doc.mission.zones;
    if (gEdit.selectedZone < 0 || gEdit.selectedZone >= int(zones.size())) {
        ImGui::TextColored(kMuted, "Зона не выбрана.");
        ImGui::TextWrapped("Выберите зону на карте или в списке вкладки «Палитра».");
        return;
    }
    const int idx = gEdit.selectedZone;
    const br::Zone& original = zones[std::size_t(idx)];
    if (sZoneDraft.index != idx ||
        (!sZoneDraft.dirty && !ImGui::IsAnyItemActive()))
        loadZoneDraft(original, idx);

    const int id = original.id;
    ImGui::TextColored(kAccent, "ЗОНА %d", id);
    if (zoneIndexAt(gEdit.doc.mission, original.x, original.y) >= 0) {
        int used = 0;
        for (const br::Trigger& t : gEdit.doc.mission.triggers)
            if (t.zone == id) ++used;
        ImGui::SameLine();
        ImGui::TextColored(kMuted, "  триггеров: %d", used);
    }
    ImGui::Separator();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##zone_name", "Имя зоны", sZoneDraft.name,
                                 sizeof(sZoneDraft.name)))
        sZoneDraft.dirty = true;
    ImGui::Spacing();
    ImGui::InputInt("X", &sZoneDraft.x);
    if (ImGui::IsItemDeactivatedAfterEdit()) sZoneDraft.dirty = true;
    ImGui::InputInt("Y", &sZoneDraft.y);
    if (ImGui::IsItemDeactivatedAfterEdit()) sZoneDraft.dirty = true;
    ImGui::InputInt("Ширина", &sZoneDraft.w);
    if (ImGui::IsItemDeactivatedAfterEdit()) sZoneDraft.dirty = true;
    ImGui::InputInt("Высота", &sZoneDraft.h);
    if (ImGui::IsItemDeactivatedAfterEdit()) sZoneDraft.dirty = true;
    const char* sides[] = {"Любая", "Люди", "Кунги", "Сторона 2",
                           "Сторона 3"};
    int sideIdx = std::clamp(sZoneDraft.side + 1, 0, 4);
    if (ImGui::Combo("Сторона", &sideIdx, sides, 5)) {
        sZoneDraft.side = sideIdx - 1;
        sZoneDraft.dirty = true;
    }
    if (!sZoneDraft.error.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s",
                           sZoneDraft.error.c_str());
    if (ImGui::Button("Применить", ImVec2(132.0f, 32.0f))) {
        br::Zone z = original;
        z.name = sZoneDraft.name;
        z.x = sZoneDraft.x;
        z.y = sZoneDraft.y;
        z.w = sZoneDraft.w;
        z.h = sZoneDraft.h;
        z.side = sZoneDraft.side;
        std::string err;
        if (updateZone(gEdit.doc, idx, z, &err)) {
            gEdit.doc.status = "зона обновлена";
            sZoneDraft.dirty = false;
            sZoneDraft.error.clear();
            loadZoneDraft(z, idx);
        } else {
            sZoneDraft.error = err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(108.0f, 32.0f)))
        loadZoneDraft(original, idx);
}

struct TriggerDraft {
    int index = -1;
    bool dirty = false;
    char name[96]{};
    char text[256]{};
    int when = 1;
    int then = 0;
    int zone = -1;
    int side = -1;
    int count = 1;
    int ticks = 0;
    std::string error;
};

TriggerDraft sTriggerDraft;

void loadTriggerDraft(const br::Trigger& t, int index) {
    copyText(sTriggerDraft.name, sizeof(sTriggerDraft.name), t.name);
    copyText(sTriggerDraft.text, sizeof(sTriggerDraft.text), t.text);
    sTriggerDraft.index = index;
    sTriggerDraft.when = int(t.when);
    sTriggerDraft.then = int(t.then);
    sTriggerDraft.zone = t.zone;
    sTriggerDraft.side = t.side;
    sTriggerDraft.count = t.count;
    sTriggerDraft.ticks = t.ticks;
    sTriggerDraft.dirty = false;
    sTriggerDraft.error.clear();
}

void drawTriggerInspector() {
    const auto& triggers = gEdit.doc.mission.triggers;
    if (gEdit.selectedTrigger < 0 ||
        gEdit.selectedTrigger >= int(triggers.size())) {
        ImGui::TextColored(kMuted, "Триггер не выбран.");
        ImGui::TextWrapped("Создайте триггер кнопкой «Новый» на вкладке «Палитра» "
                           "или выберите его в списке.");
        return;
    }
    const int idx = gEdit.selectedTrigger;
    const br::Trigger& original = triggers[std::size_t(idx)];
    if (sTriggerDraft.index != idx ||
        (!sTriggerDraft.dirty && !ImGui::IsAnyItemActive()))
        loadTriggerDraft(original, idx);
    ImGui::TextColored(kAccent, "ТРИГГЕР %d", original.id);
    ImGui::Separator();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##tr_name", "Имя триггера",
                                 sTriggerDraft.name,
                                 sizeof(sTriggerDraft.name)))
        sTriggerDraft.dirty = true;
    const char* whens[] = {"Не задано", "Время", "Вход в зону",
                           "Юниты в зоне"};
    const char* thens[] = {"Не задано", "Победа", "Поражение",
                           "Сообщение"};
    if (ImGui::Combo("Условие", &sTriggerDraft.when, whens, 4))
        sTriggerDraft.dirty = true;
    if (ImGui::Combo("Действие", &sTriggerDraft.then, thens, 4))
        sTriggerDraft.dirty = true;
    const br::Zone* zref = nullptr;
    for (const br::Zone& z : gEdit.doc.mission.zones)
        if (z.id == sTriggerDraft.zone) zref = &z;
    const std::string zpreview = zref
        ? "Зона " + std::to_string(zref->id) +
              (zref->name.empty() ? std::string() : ": " + zref->name)
        : std::string("Без зоны");
    if (ImGui::BeginCombo("Зона", zpreview.c_str())) {
        if (ImGui::Selectable("Без зоны", sTriggerDraft.zone < 0)) {
            sTriggerDraft.zone = -1;
            sTriggerDraft.dirty = true;
        }
        for (const br::Zone& z : gEdit.doc.mission.zones) {
            const std::string text = "Зона " + std::to_string(z.id) +
                (z.name.empty() ? std::string() : ": " + z.name);
            if (ImGui::Selectable(text.c_str(), sTriggerDraft.zone == z.id)) {
                sTriggerDraft.zone = z.id;
                sTriggerDraft.dirty = true;
            }
        }
        ImGui::EndCombo();
    }
    int sideIdx = std::clamp(sTriggerDraft.side + 1, 0, 4);
    const char* sides[] = {"Любая", "Люди", "Кунги", "Сторона 2",
                           "Сторона 3"};
    if (ImGui::Combo("Сторона", &sideIdx, sides, 5)) {
        sTriggerDraft.side = sideIdx - 1;
        sTriggerDraft.dirty = true;
    }
    if (ImGui::InputInt("Количество", &sTriggerDraft.count))
        sTriggerDraft.dirty = true;
    if (ImGui::InputInt("Тики", &sTriggerDraft.ticks))
        sTriggerDraft.dirty = true;
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextMultiline("##tr_text", sTriggerDraft.text,
                                  sizeof(sTriggerDraft.text),
                                  ImVec2(-FLT_MIN, 70.0f)))
        sTriggerDraft.dirty = true;
    if (!sTriggerDraft.error.empty())
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.38f, 1.0f), "%s",
                           sTriggerDraft.error.c_str());
    if (ImGui::Button("Применить", ImVec2(132.0f, 32.0f))) {
        br::Trigger t = original;
        t.name = sTriggerDraft.name;
        t.text = sTriggerDraft.text;
        t.when = static_cast<br::TriggerWhen>(sTriggerDraft.when);
        t.then = static_cast<br::TriggerThen>(sTriggerDraft.then);
        t.zone = sTriggerDraft.zone;
        t.side = sTriggerDraft.side;
        t.count = sTriggerDraft.count;
        t.ticks = sTriggerDraft.ticks;
        std::string err;
        if (updateTrigger(gEdit.doc, idx, t, &err)) {
            gEdit.doc.status = "триггер обновлён";
            sTriggerDraft.dirty = false;
            sTriggerDraft.error.clear();
            loadTriggerDraft(t, idx);
        } else {
            sTriggerDraft.error = err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Сбросить", ImVec2(108.0f, 32.0f)))
        loadTriggerDraft(original, idx);
}

void drawInspector(const ImGuiShellDeps& deps) {
    switch (gEdit.mode) {
        case ModeTerrain:
            ImGui::TextColored(kAccent, "МЕСТНОСТЬ");
            drawTilePreview(deps, gEdit.brush, 84.0f);
            ImGui::Text("Тайл: %d", gEdit.brush);
            ImGui::TextColored(kMuted, "Кисть: %s",
                               gEdit.terrainTool == TerrainTool::Brush ? "кисть"
                               : gEdit.terrainTool == TerrainTool::Fill ? "заливка"
                               : gEdit.terrainTool == TerrainTool::Pick ? "пипетка"
                                                                         : "выделение");
            ImGui::TextWrapped("Колесо — масштаб под курсором. Shift+ЛКМ — выделение области.");
            break;
        case ModeUnits: {
            ImGui::TextColored(kAccent, "ЮНИТЫ");
            if (const br::UnitSprite* d = deps.catalog->byId(gEdit.unitType)) {
                ImGui::Text("%s (id %d)", d->name.c_str(), d->id);
                ImGui::TextColored(kMuted, "Скорость: %d", d->moveSpeed);
            }
            const char* sides[] = {"Люди", "Кунги", "Нейтралы"};
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::Combo("Сторона", &gEdit.unitSide, sides, 3))
                gEdit.doc.status = "сторона юнита: " +
                    std::to_string(gEdit.unitSide);
            ImGui::TextWrapped("ЛКМ по карте — поставить выбранного юнита; ПКМ — убрать.");
            break;
        }
        case ModeBuildings:
            ImGui::TextColored(kAccent, "ЗДАНИЯ");
            if (gEdit.buildType >= 0 &&
                gEdit.buildType < int(gBuildings.size())) {
                const BuildingBrush& b = gBuildings[std::size_t(gEdit.buildType)];
                ImGui::Text("%s", b.name.c_str());
                ImGui::TextColored(kMuted, "Размер: %dx%d", b.size, b.size);
                drawTilePreview(deps, b.center, 84.0f);
            }
            ImGui::TextWrapped("ЛКМ по карте — поставить здание; ПКМ — убрать.");
            break;
        case ModeZones:
            drawZoneInspector();
            break;
        case ModeTriggers:
            drawTriggerInspector();
            break;
        default:
            break;
    }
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
            if (ImGui::ImageButton("##tile", texRef(tex), ImVec2(36.0f, 36.0f),
                                   uv0, uv1)) {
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
            if (ImGui::ImageButton("##unit", texRef(tex), ImVec2(36.0f, 36.0f),
                                   uv0, uv1)) {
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
            if (ImGui::ImageButton("##building", texRef(tex),
                                   ImVec2(36.0f, 36.0f), uv0, uv1)) {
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

void drawTriggersPalette() {
    const auto& triggers = gEdit.doc.mission.triggers;
    if (ImGui::Button("Новый триггер", ImVec2(-FLT_MIN, 28.0f))) {
        br::Trigger t;
        t.ticks = 1500;
        t.then = br::TriggerThen::Message;
        t.text = "Новое сообщение";
        std::string err;
        const int idx = addTrigger(gEdit.doc, t, &err);
        if (idx >= 0) {
            gEdit.selectedTrigger = idx;
            gEdit.selectedZone = -1;
            gEdit.doc.status = "триггер добавлен";
        } else {
            gEdit.doc.status = "ошибка: " + err;
        }
    }
    ImGui::Separator();
    if (triggers.empty()) ImGui::TextColored(kMuted, "Триггеров пока нет.");
    for (int i = 0; i < int(triggers.size()); ++i) {
        const br::Trigger& t = triggers[std::size_t(i)];
        std::string label = "Триггер " + std::to_string(t.id);
        if (!t.name.empty()) label += " — " + t.name;
        if (ImGui::Selectable(label.c_str(),
                              gEdit.selectedTrigger == i)) {
            gEdit.selectedTrigger = i;
            gEdit.selectedZone = -1;
            gEdit.doc.status = "выбран триггер " + std::to_string(t.id);
        }
    }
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
        switch (gEdit.rightTab) {
            case RightTab::Inspector: drawInspector(deps); break;
            case RightTab::Layers: drawLayers(); break;
            case RightTab::Palette: drawPalette(deps); break;
            case RightTab::Problems: drawProblems(deps); break;
        }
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
            tool = "Подставить";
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
    if (gEdit.helpOpen || gEdit.resizeOpen || gEdit.textOpen ||
        deps.files->modalOpen())
        return;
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
    drawStatusBar(float(kCanvasHeight) - kStatusHeight);
}

void renderImguiShell(SDL_Renderer* ren) {
    if (!sInitialized) return;
    ImGui::Render();
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren);
}

}  // namespace ed
