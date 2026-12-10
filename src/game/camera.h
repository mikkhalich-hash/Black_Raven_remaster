// game/camera — привязка игровой камеры к вьюпорту HUD.
#pragma once

#include "render/camera.h"
#include "ui/ui_config.h"

// Синхронизирует размер вьюпорта камеры с игровой областью HUD.
void syncGameCameraViewport(Camera& cam, int viewW = kWidth,
                            int viewH = kHeight);
