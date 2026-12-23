#include "editor/input.h"

#include "editor/editor_state.h"
#include "editor/input_internal.h"

namespace ed {

void pollEditorEvents(EditorRuntime& rt) {
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        SDL_ConvertEventToRenderCoordinates(rt.ren, &ev);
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
            if (ev.type == SDL_EVENT_KEY_DOWN)
                handleEditorKeyEvent(ev, rt);
            else if (ev.type == SDL_EVENT_TEXT_INPUT)
                handleEditorTextInputEvent(ev, rt);
            else if (ev.type == SDL_EVENT_QUIT)
                handleEditorOtherEvent(ev, rt);
            continue;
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
