// editor/ui_helpers — небольшие общие помощники UI/метаданных редактора.
#pragma once

#include <SDL3/SDL.h>

#include <string>

#include "core/json.h"
#include "core/map.h"

namespace ed {

inline constexpr int kZoomSteps[] = {1, 2, 3, 4, 6, 8};
inline constexpr int kZoomCount =
    int(sizeof(kZoomSteps) / sizeof(kZoomSteps[0]));

int zoomValue(int index);
int zoomUp(int index);
int zoomDown(int index);
int zoomToFit(const br::MapData& map);
void normalizeToolForMode();

int buildingCount();
void paletteRect(SDL_FRect& out);
void mouseToCell(float mx, float my, const br::MapData& map);
bool pickCell(const br::MapData& map, int x, int y);

void applySection(br::MapData& map, std::uint8_t id,
                  const br::json::Value& value);
void setField(br::json::Value& obj, const char* key, const std::string& text);
void setNumber(br::json::Value& obj, const char* key, double num);
double getNumber(const br::json::Value& obj, const char* key, double fallback);
std::string getString(const br::json::Value& obj, const char* key);

}  // namespace ed
