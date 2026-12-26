// editor/imgui_dialogs — модальные окна редактора на общем ImGui-шрифте.
#pragma once

#include "editor/imgui_shell.h"

namespace ed {
void drawImguiModals(const ImGuiShellDeps& deps);
void resetImguiModalState();
}  // namespace ed
