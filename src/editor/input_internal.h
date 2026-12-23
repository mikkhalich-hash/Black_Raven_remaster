#pragma once

#include "editor/input.h"

namespace ed {
void handleEditorKeyEvent(const SDL_Event& ev, EditorRuntime& rt);
void handleEditorOtherEvent(const SDL_Event& ev, EditorRuntime& rt);
void handleEditorTextInputEvent(const SDL_Event& ev, EditorRuntime& rt);
}
