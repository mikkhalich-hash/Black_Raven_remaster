// core/sounds — звуковые эффекты: реализация.
//
// Подробное описание — в core/sounds.h.
//
// Зависимости: core/json.h.
#include "core/sounds.h"

#include "core/json.h"
#include "core/unit_limits.h"

namespace br {

namespace {

std::string fieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

int fieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

}  // namespace

const SoundEffect* SoundData::byId(int id) const {
    for (const SoundEffect& e : effects)
        if (e.id == id) return &e;
    return nullptr;
}

std::string loadSounds(const std::string& path, SoundData& out) {
    json::Value root;
    std::string err;
    if (!json::parseFile(path, root, err)) return err;
    if (!root.isObject()) return path + ": ожидался объект";

    out.effects.clear();
    if (const json::Value* list = root.find("effects")) {
        if (!list->isArray()) return path + ": effects не массив";
        for (const json::Value& item : list->items()) {
            SoundEffect e;
            e.id = fieldInt(item, "id", -1);
            e.name = fieldStr(item, "name");
            e.wav = fieldStr(item, "wav");
            e.trigger = fieldStr(item, "trigger");
            if (e.id < 0 || e.id >= kMaxUnitTypes)
                return path + ": id звука вне 0.." +
                       std::to_string(kMaxUnitTypeId);
            if (e.wav.empty())
                return path + ": у звука " + std::to_string(e.id) + " пустой wav";
            for (const SoundEffect& other : out.effects)
                if (other.id == e.id)
                    return path + ": звук " + std::to_string(e.id) +
                           " повторяется";
            out.effects.push_back(std::move(e));
        }
    }
    if (out.effects.empty()) return path + ": пустой список effects";

    out.impactByUnit.assign(kMaxUnitTypes, -1);
    if (const json::Value* list = root.find("impact_by_unit_type")) {
        if (!list->isArray()) return path + ": impact_by_unit_type не массив";
        for (const json::Value& item : list->items()) {
            const int type = fieldInt(item, "type", -1);
            const int fx = fieldInt(item, "effect", -1);
            if (type < 0 || type >= kMaxUnitTypes)
                return path + ": тип удара вне 0.." +
                       std::to_string(kMaxUnitTypeId);
            if (fx >= 0 && !out.byId(fx))
                return path + ": тип " + std::to_string(type) +
                       " ссылается на неизвестный звук " + std::to_string(fx);
            out.impactByUnit[std::size_t(type)] = fx;
        }
    }
    return {};
}

}  // namespace br
