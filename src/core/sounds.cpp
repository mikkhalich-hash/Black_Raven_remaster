// core/sounds — звуковые эффекты: реализация.
//
// Подробное описание — в core/sounds.h.
//
// Зависимости: core/json.h, core/load_util.h.
#include "core/sounds.h"

#include "core/json.h"
#include "core/load_util.h"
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

tl::expected<SoundData, LoadError> loadSounds(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    if (!root.isObject()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path, "",
                                        "ожидался объект"});
    }

    SoundData out;
    if (const json::Value* list = root.find("effects")) {
        if (!list->isArray()) {
            return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                            "effects", "не массив"});
        }
        for (const json::Value& item : list->items()) {
            SoundEffect e;
            e.id = fieldInt(item, "id", -1);
            e.name = fieldStr(item, "name");
            e.wav = fieldStr(item, "wav");
            e.trigger = fieldStr(item, "trigger");
            if (e.id < 0 || e.id >= kMaxUnitTypes) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "effects",
                    "id звука вне 0.." + std::to_string(kMaxUnitTypeId)});
            }
            if (e.wav.empty()) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "effects",
                    "у звука " + std::to_string(e.id) + " пустой wav"});
            }
            for (const SoundEffect& other : out.effects) {
                if (other.id == e.id) {
                    return tl::unexpected(LoadError{
                        LoadError::Code::InvalidData, path, "effects",
                        "звук " + std::to_string(e.id) + " повторяется"});
                }
            }
            out.effects.push_back(std::move(e));
        }
    }
    if (out.effects.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        "effects", "пустой список"});
    }

    out.impactByUnit.assign(kMaxUnitTypes, -1);
    if (const json::Value* list = root.find("impact_by_unit_type")) {
        if (!list->isArray()) {
            return tl::unexpected(LoadError{
                LoadError::Code::InvalidData, path, "impact_by_unit_type",
                "не массив"});
        }
        for (const json::Value& item : list->items()) {
            const int type = fieldInt(item, "type", -1);
            const int fx = fieldInt(item, "effect", -1);
            if (type < 0 || type >= kMaxUnitTypes) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "impact_by_unit_type",
                    "тип удара вне 0.." + std::to_string(kMaxUnitTypeId)});
            }
            if (fx >= 0 && !out.byId(fx)) {
                return tl::unexpected(LoadError{
                    LoadError::Code::InvalidData, path, "impact_by_unit_type",
                    "тип " + std::to_string(type) +
                        " ссылается на неизвестный звук " +
                        std::to_string(fx)});
            }
            out.impactByUnit[std::size_t(type)] = fx;
        }
    }
    return out;
}

std::string loadSounds(const std::string& path, SoundData& out) {
    auto result = loadSounds(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

}  // namespace br
