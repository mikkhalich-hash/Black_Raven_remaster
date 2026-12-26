#include "editor/input.h"

#include "editor/editor_state.h"
#include "editor/imgui_shell.h"
#include "editor/input_internal.h"

namespace ed {

void pollEditorEvents(EditorRuntime& rt) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        SDL_ConvertEventToRenderCoordinates(rt.ren, &ev);
        if (gEdit.imguiShell) imguiShellProcessEvent(&ev);
        if (gEdit.helpOpen) {
            if (ev.type == SDL_EVENT_KEY_DOWN &&
                (ev.key.key == SDLK_F1 || ev.key.key == SDLK_ESCAPE))
                gEdit.helpOpen = false;
            if (ev.type != SDL_EVENT_QUIT) continue;
        }
        if (gEdit.problemsOpen) {
            if (ev.type == SDL_EVENT_KEY_DOWN &&
                (ev.key.key == SDLK_F8 || ev.key.key == SDLK_ESCAPE))
                gEdit.problemsOpen = false;
            if (ev.type != SDL_EVENT_QUIT) continue;
        }
        if (gEdit.resizeOpen && ev.type != SDL_EVENT_KEY_DOWN &&
            ev.type != SDL_EVENT_QUIT)
            continue;
        if (gEdit.textOpen) {
            if (!gEdit.imguiShell) {
                if (ev.type == SDL_EVENT_KEY_DOWN)
                    handleEditorKeyEvent(ev, rt);
                else if (ev.type == SDL_EVENT_TEXT_INPUT)
                    handleEditorTextInputEvent(ev, rt);
                else if (ev.type == SDL_EVENT_QUIT)
                    handleEditorOtherEvent(ev, rt);
            } else if (ev.type == SDL_EVENT_QUIT) {
                handleEditorOtherEvent(ev, rt);
            }
            continue;
        }
        if (gEdit.imguiShell) {
            if ((ev.type == SDL_EVENT_KEY_DOWN ||
                 ev.type == SDL_EVENT_TEXT_INPUT) &&
                imguiShellWantsTextInput())
                continue;
            if ((ev.type == SDL_EVENT_MOUSE_MOTION ||
                 ev.type == SDL_EVENT_MOUSE_WHEEL ||
                 ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN) &&
                imguiShellWantsMouse() &&
                !(rt.painting && *rt.painting))
                continue;
            if (!(rt.painting && *rt.painting) &&
                (ev.type == SDL_EVENT_MOUSE_MOTION ||
                 ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                 ev.type == SDL_EVENT_MOUSE_WHEEL)) {
                float mx = -1.0f;
                float my = -1.0f;
                if (ev.type == SDL_EVENT_MOUSE_MOTION) {
                    mx = ev.motion.x;
                    my = ev.motion.y;
                } else if (ev.type == SDL_EVENT_MOUSE_WHEEL) {
                    mx = ev.wheel.mouse_x;
                    my = ev.wheel.mouse_y;
                } else {
                    mx = ev.button.x;
                    my = ev.button.y;
                }
                const bool inMap = mx >= gEdit.viewX &&
                    mx < gEdit.viewX + gEdit.viewW &&
                    my >= gEdit.viewY &&
                    my < gEdit.viewY + gEdit.viewH;
                if (!inMap) continue;
            }
        }
        if (ev.type == SDL_EVENT_KEY_DOWN)
            handleEditorKeyEvent(ev, rt);
        else if (ev.type == SDL_EVENT_TEXT_INPUT)
            handleEditorTextInputEvent(ev, rt);
        else
            handleEditorOtherEvent(ev, rt);
    }
}

}  // namespace ed
