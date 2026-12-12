// ui/hud_minimap — интерактивная миникарта PC-интерфейса.
//
// Зачем: в оригинале миникарты не было, а без неё управлять картой 64x64
// неудобно. Миникарта показывает разведанный ландшафт, юнитов и здания,
// рамку текущей камеры и принимает клики (перенос камеры) и ПКМ (приказ).
//
// Раскладка НЕ захардкожена: положение, размер, привязка и толщина рамки
// берутся из MinimapLayoutConfig (assets/data/ui.json, блок "minimap"),
// поэтому миникарту можно двигать без пересборки.
//
// Модуль рисует и переводит координаты; состояние мира не меняет.
// Ландшафт и туман кэшируются в потоковой текстуре до изменения tick/стороны.
//
// Зависимости: SDL3, core (content, sim, fog, terrain), render/camera,
// ui/ui_config.
#pragma once

#include <SDL3/SDL.h>

#include "core/content.h"
#include "core/fog.h"
#include "core/sim.h"
#include "ui/ui_config.h"

// Прямоугольник миникарты на экране (для окна заданного размера).
SDL_FRect minimapRectOnScreen(const MinimapLayoutConfig& config, int windowWidth,
                              int windowHeight);

// Попадает ли точка в миникарту.
bool minimapContains(const MinimapLayoutConfig& config, int windowWidth,
                     int windowHeight, float x, float y);

// Переводит точку экрана в клетку карты (для кликов по миникарте).
//
// Вход: config; размеры окна; x, y — точка; mapWidth/mapHeight — карта.
// Выход: cx, cy — клетка (может быть за границей; вызывающий проверяет).
void minimapCellAt(const MinimapLayoutConfig& config, int windowWidth,
                   int windowHeight, float x, float y, int mapWidth,
                   int mapHeight, int& cx, int& cy);

// Рисует миникарту и рамку камеры.
//
// Вход: ren; config; content (местность и здания); sim; fog; cam;
//       playerSide — чья сторона; размеры окна.
void drawMinimap(SDL_Renderer* ren, const MinimapLayoutConfig& config,
                 const br::Content& content, const br::SimState& sim,
                 const br::FogState& fog, int camZoom, float camX, float camY,
                 int playerSide, int windowWidth, int windowHeight);

// Освобождает кэшированную текстуру миникарты.
void destroyMinimapResources();

// Сбрасывает кэш ландшафта/тумана: вызывается при перезапуске миссии,
// когда content.map.tiles перезагружен с диска, а tick снова 0.
void invalidateMinimapCache();
