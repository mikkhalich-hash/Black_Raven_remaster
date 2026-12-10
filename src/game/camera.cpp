// game/camera — привязка игровой камеры к размерам вьюпорта HUD.
#include "game/camera.h"

#include "ui/hud.h"

void syncGameCameraViewport(Camera& cam, int viewW, int viewH) {
    const SDL_FRect vp = gameViewportRect(viewW, viewH);
    cam.viewW = vp.w;
    cam.viewH = vp.h;
}
