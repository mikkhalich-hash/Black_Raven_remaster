// editor/imgui_dialogs — модальные окна редактора на общем ImGui-шрифте.
#include "editor/imgui_dialogs.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/content.h"
#include "editor/editor_state.h"
#include "editor/files.h"
#include "editor/help_content.h"
#include "editor/layout.h"
#include "editor/operations.h"
#include "imgui.h"

namespace ed {

namespace {

const ImVec4 kAccent(0.96f, 0.82f, 0.26f, 1.0f);
const ImVec4 kMuted(0.62f, 0.67f, 0.75f, 1.0f);
const ImVec4 kRed(1.0f, 0.45f, 0.38f, 1.0f);

constexpr ImGuiWindowFlags kModalFlags =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoBringToFrontOnFocus;

bool beginModal(const char* id, float width, float height) {
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImGui::GetIO().DisplaySize,
        IM_COL32(7, 9, 14, 175));
    ImGui::SetNextWindowPos(
        ImVec2((float(kCanvasWidth) - width) * 0.5f,
               (float(kCanvasHeight) - height) * 0.5f),
        ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(width, height), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.115f, 0.125f, 0.16f, 1.0f));
    return ImGui::Begin(id, nullptr, kModalFlags);
}

void endModal() {
    ImGui::End();
    ImGui::PopStyleColor();
}

bool applyTextEdit(const ImGuiShellDeps& deps) {
    std::string err;
    bool ok = false;
    if (gEdit.textTarget == 0 && gEdit.selectedZone >= 0 &&
        gEdit.selectedZone < int(gEdit.doc.mission.zones.size())) {
        br::Zone z = gEdit.doc.mission.zones[
            std::size_t(gEdit.selectedZone)];
        z.name = gEdit.textBuffer;
        ok = updateZone(gEdit.doc, gEdit.selectedZone, z, &err);
    } else if (gEdit.textTarget == 1 && gEdit.selectedTrigger >= 0 &&
               gEdit.selectedTrigger <
                   int(gEdit.doc.mission.triggers.size())) {
        br::Trigger t = gEdit.doc.mission.triggers[
            std::size_t(gEdit.selectedTrigger)];
        t.name = gEdit.textBuffer;
        ok = updateTrigger(gEdit.doc, gEdit.selectedTrigger, t, &err);
    } else if (gEdit.textTarget == 2 && gEdit.selectedTrigger >= 0 &&
               gEdit.selectedTrigger <
                   int(gEdit.doc.mission.triggers.size())) {
        br::Trigger t = gEdit.doc.mission.triggers[
            std::size_t(gEdit.selectedTrigger)];
        t.text = gEdit.textBuffer;
        ok = updateTrigger(gEdit.doc, gEdit.selectedTrigger, t, &err);
    } else {
        err = "объект для ввода больше не выбран";
    }
    if (!ok) {
        gEdit.textError = err;
        return false;
    }
    gEdit.textOpen = false;
    if (deps.window) SDL_StopTextInput(deps.window);
    gEdit.doc.status = "текст изменён";
    return true;
}

void drawHelpDialog() {
    if (!beginModal("##help_dialog", 1000.0f, 500.0f)) {
        endModal();
        return;
    }
    ImGui::TextColored(kAccent, "СПРАВКА — ГОРЯЧИЕ КЛАВИШИ");
    ImGui::SameLine(ImGui::GetWindowWidth() - 178.0f);
    if (ImGui::Button("Закрыть  (Esc)", ImVec2(156.0f, 28.0f)))
        gEdit.helpOpen = false;
    ImGui::TextColored(kMuted,
                       "F1 или Esc закрывают справку; ввод под окном блокируется.");
    ImGui::Separator();
    if (ImGui::BeginTable("##help_columns", 2,
                          ImGuiTableFlags_SizingStretchSame |
                              ImGuiTableFlags_NoSavedSettings)) {
        ImGui::TableNextColumn();
        ImGui::TextColored(kAccent, "ОСНОВНЫЕ КОМАНДЫ");
        for (const char* line : help_content::kLeftKeys) {
            ImGui::TextWrapped("%s", line);
        }
        ImGui::TableNextColumn();
        ImGui::TextColored(kAccent, "МЫШЬ, ЗОНЫ И ИНСПЕКТОР");
        for (const char* line : help_content::kRightKeys) {
            ImGui::TextWrapped("%s", line);
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    ImGui::TextColored(kMuted, "%s", help_content::kFooter1);
    ImGui::TextColored(kMuted, "%s", help_content::kFooter2);
    endModal();
}

void adjustResizeValue(int& value, int delta) {
    value = std::clamp(value + delta, 8, 256);
    gEdit.resizeMessage.clear();
}

bool drawResizeDialog() {
    if (!beginModal("##resize_dialog", 560.0f, 260.0f)) {
        endModal();
        return false;
    }
    ImGui::TextColored(kAccent, "РАЗМЕР КАРТЫ");
    ImGui::Text("Было: %ux%u", unsigned(gEdit.doc.map.width),
                unsigned(gEdit.doc.map.height));
    ImGui::Separator();
    auto row = [](const char* label, int& value) {
        ImGui::PushID(label);
        ImGui::Text("%s: %d", label, value);
        ImGui::SameLine();
        if (ImGui::Button("-8")) adjustResizeValue(value, -8);
        ImGui::SameLine();
        if (ImGui::Button("-1")) adjustResizeValue(value, -1);
        ImGui::SameLine();
        if (ImGui::Button("+1")) adjustResizeValue(value, 1);
        ImGui::SameLine();
        if (ImGui::Button("+8")) adjustResizeValue(value, 8);
        ImGui::PopID();
    };
    row("Ширина", gEdit.resizeW);
    row("Высота", gEdit.resizeH);
    ImGui::Spacing();
    ImGui::TextColored(kMuted,
                       "Стрелки — изменить на 1, Shift+стрелки — на 8. "
                       "Enter — применить, Esc — отменить.");
    ImGui::TextColored(kMuted,
                       "Сжатие запрещено, если за границей остаются объекты.");
    if (!gEdit.resizeMessage.empty())
        ImGui::TextColored(kRed, "%s", gEdit.resizeMessage.c_str());
    ImGui::Spacing();
    if (ImGui::Button("Применить", ImVec2(140.0f, 32.0f))) {
        std::string err;
        if (resizeMap(gEdit.doc, gEdit.resizeW, gEdit.resizeH, 1, &err)) {
            gEdit.resizeOpen = false;
            gEdit.doc.status = "размер карты: " +
                std::to_string(gEdit.resizeW) + "x" +
                std::to_string(gEdit.resizeH);
        } else {
            gEdit.resizeMessage = err;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Отмена", ImVec2(120.0f, 32.0f))) {
        gEdit.resizeOpen = false;
        gEdit.doc.status = "изменение размера отменено";
    }
    endModal();
    return true;
}

bool sTextEditing = false;
bool sTextFocusPending = false;
char sTextBuffer[256]{};

void drawTextEditDialog(const ImGuiShellDeps& deps) {
    if (!sTextEditing) {
        std::snprintf(sTextBuffer, sizeof(sTextBuffer), "%s",
                      gEdit.textBuffer.c_str());
        sTextEditing = true;
        sTextFocusPending = true;
    }
    if (!beginModal("##text_edit_dialog", 720.0f, 190.0f)) {
        endModal();
        return;
    }
    ImGui::TextColored(kAccent, "%s", gEdit.textTitle.c_str());
    ImGui::TextColored(kMuted, "Enter — применить, Esc — отменить");
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (sTextFocusPending) {
        ImGui::SetKeyboardFocusHere();
        sTextFocusPending = false;
    }
    const bool entered = ImGui::InputText(
        "##text_edit_field", sTextBuffer, sizeof(sTextBuffer),
        ImGuiInputTextFlags_EnterReturnsTrue);
    gEdit.textBuffer = sTextBuffer;
    if (!gEdit.textError.empty())
        ImGui::TextColored(kRed, "%s", gEdit.textError.c_str());
    if (entered) applyTextEdit(deps);
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        gEdit.textOpen = false;
        if (deps.window) SDL_StopTextInput(deps.window);
        gEdit.doc.status = "ввод отменён";
        sTextEditing = false;
        endModal();
        return;
    }
    if (ImGui::Button("Применить", ImVec2(140.0f, 32.0f)))
        applyTextEdit(deps);
    ImGui::SameLine();
    if (ImGui::Button("Отмена", ImVec2(120.0f, 32.0f))) {
        gEdit.textOpen = false;
        if (deps.window) SDL_StopTextInput(deps.window);
        gEdit.doc.status = "ввод отменён";
        sTextEditing = false;
    }
    if (!gEdit.textOpen) sTextEditing = false;
    endModal();
}

void drawConfirmDialog(const ImGuiShellDeps& deps) {
    FileOps& files = *deps.files;
    const PendingAction pending = files.pendingAction();
    if (!beginModal("##confirm_dialog", 600.0f, 205.0f)) {
        endModal();
        return;
    }
    ImGui::TextColored(kAccent, "НЕСОХРАНЁННЫЕ ИЗМЕНЕНИЯ");
    ImGui::TextWrapped("Что сделать с текущей картой?");
    if (pending == PendingAction::Open)
        ImGui::TextWrapped(
            "Сохранить изменения перед открытием другой карты?");
    else if (pending == PendingAction::New)
        ImGui::TextWrapped(
            "Сохранить изменения перед созданием новой карты?");
    else if (pending == PendingAction::Quit)
        ImGui::TextWrapped(
            "Сохранить изменения перед выходом из редактора?");
    ImGui::Spacing();
    ImGui::TextColored(kMuted,
                       "Стрелки — выбрать, Enter — подтвердить, Esc — отмена");
    const char* labels[3] = {"Сохранить", "Не сохранять", "Отмена"};
    const int focused = files.confirmFocus();
    const float widths[3] = {140.0f, 160.0f, 120.0f};
    for (int i = 0; i < 3; ++i) {
        if (i > 0) ImGui::SameLine();
        if (i == focused) {
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImVec4(0.24f, 0.38f, 0.55f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
        }
        if (ImGui::Button(labels[i], ImVec2(widths[i], 32.0f)))
            files.clickConfirmButton(i);
        if (i == focused) ImGui::PopStyleColor(2);
    }
    endModal();
}

}  // namespace

void drawImguiModals(const ImGuiShellDeps& deps) {
    if (!deps.files) return;
    if (gEdit.helpOpen) {
        drawHelpDialog();
        return;
    }
    if (gEdit.resizeOpen) {
        drawResizeDialog();
        return;
    }
    if (gEdit.textOpen) {
        drawTextEditDialog(deps);
        return;
    }
    if (deps.files->modalOpen()) drawConfirmDialog(deps);
}

void resetImguiModalState() {
    sTextEditing = false;
    sTextFocusPending = false;
    sTextBuffer[0] = '\0';
}

}  // namespace ed
