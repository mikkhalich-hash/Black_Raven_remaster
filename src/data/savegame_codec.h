// data/savegame_codec — сериализация сущностей сохранения в JSON.
#pragma once

#include <string>
#include <vector>

#include "core/content.h"
#include "core/json.h"
#include "core/sim.h"

namespace br {
namespace data {
namespace detail {

json::Value jnum(double v);
json::Value jbool(bool v);
json::Value jstr(const std::string& v);
json::Value jarr();
json::Value jobj();
void put(json::Value& obj, const char* key, json::Value value);

int getInt(const json::Value& obj, const char* key, int fallback = 0);
double getNum(const json::Value& obj, const char* key, double fallback = 0.0);
bool getBool(const json::Value& obj, const char* key, bool fallback = false);
const json::Value* field(const json::Value& obj, const char* key);

json::Value unitToJson(const UnitState& u);
json::Value buildingToJson(const BuildingState& b);

}  // namespace detail
}  // namespace data
}  // namespace br
