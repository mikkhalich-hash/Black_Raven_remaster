// editor/imgui_inspector — контекстный инспектор правого дока редактора.
#include "editor/imgui_inspector.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>

#include "core/content.h"
#include "editor/editor_state.h"
#include "editor/operations.h"
#include "editor/selection.h"
#include "imgui.h"
#include "render/atlas.h"
#include "render/units.h"

namespace ed {

namespace {

const ImVec4 kAccent(0.96f, 0.82f, 0.26f, 1.0f);
const ImVec4 kMuted(0.62f, 0.67f, 0.75f, 1.0f);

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

void copyText(char* dst, std::size_t cap, const std::string& text) {
    if (!dst || cap == 0) return;
    std::snprintf(dst, cap, "%s", text.c_str());
}

void drawTilePreview(const ImGuiShellDeps& deps, int tile, float size) {
    if (!deps.atlas || !deps.atlas->texture()) return;
    const SDL_FRect src = deps.atlas->srcRect(tile);
    ImVec2 uv0;
    ImVec2 uv1;
    if (!textureUv(deps.atlas->texture(), src, uv0, uv1)) return;
    pushNearestSampler();
    ImGui::Image(texRef(deps.atlas->texture()), ImVec2(size, size), uv0, uv1);
    popNearestSampler();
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
    if (triggerReadOnly(original)) {
        ImGui::TextColored(kAccent, "ТРИГГЕР %d", original.id);
        ImGui::Separator();
        ImGui::TextWrapped(
            "Неизвестный тип условия или действия из более нового файла: "
            "запись доступна только для чтения и сохраняется без изменений.");
        ImGui::Text("when: %s",
                    original.whenRaw.empty()
                        ? "(известный тип не задан)"
                        : original.whenRaw.c_str());
        ImGui::Text("then: %s",
                    original.thenRaw.empty()
                        ? "(известный тип не задан)"
                        : original.thenRaw.c_str());
        ImGui::Text("Имя: %s", original.name.c_str());
        ImGui::Text("Зона: %d, сторона: %d, количество: %d, тики: %d",
                    original.zone, original.side, original.count,
                    original.ticks);
        if (original.then == br::TriggerThen::Message &&
            !original.text.empty())
            ImGui::TextWrapped("Текст: %s", original.text.c_str());
        ImGui::TextColored(kMuted,
                           "Неизвестные типы не исполняются текущей "
                           "версией игры.");
        return;
    }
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

}  // namespace

void drawInspectorDock(const ImGuiShellDeps& deps) {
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
            ImGui::Separator();
            if (hasSelectedUnit()) {
                const br::UnitRecord& u = gEdit.doc.map.units[
                    std::size_t(gEdit.selectedUnit)];
                ImGui::TextColored(kAccent, "ВЫБРАННЫЙ ЮНИТ");
                ImGui::Text("Тип: %d, сторона: %d, клетка: %d,%d",
                            int(u.type), int(u.owner), int(u.x), int(u.y));
            } else {
                ImGui::TextColored(kMuted, "Юнит не выбран.");
            }
            ImGui::TextWrapped("Выбор: ЛКМ по юниту. Подставить: ЛКМ по карте. ПКМ — убрать.");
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
            ImGui::Separator();
            if (hasSelectedBuilding()) {
                const int tile = gEdit.doc.map.tile(
                    std::uint16_t(gEdit.selectedBuildingX),
                    std::uint16_t(gEdit.selectedBuildingY));
                ImGui::TextColored(kAccent, "ВЫБРАННОЕ ЗДАНИЕ");
                std::string name;
                for (const BuildingBrush& b : gBuildings)
                    if (b.center == tile) { name = b.name; break; }
                const char* shown = name.empty() ? "здание" : name.c_str();
                ImGui::Text("%s, клетка %d,%d", shown,
                            gEdit.selectedBuildingX,
                            gEdit.selectedBuildingY);
            } else {
                ImGui::TextColored(kMuted, "Здание не выбрано.");
            }
            ImGui::TextWrapped("Выбор: ЛКМ по зданию. Подставить: ЛКМ по карте. ПКМ — убрать.");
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

}  // namespace ed
