// core/mission — описание миссии: реализация.
//
// Подробное описание — в core/mission.h.
//
// Зависимости: core/json.h, core/map.h.
#include "core/mission.h"

#include "core/file_io.h"
#include "core/json.h"
#include "core/load_util.h"

namespace br {

namespace {

// Строка «when»/«then» триггера в enum.
TriggerWhen whenOf(const std::string& s) {
    if (s == "time") return TriggerWhen::Time;
    if (s == "zone_entered") return TriggerWhen::ZoneEntered;
    if (s == "units_in_zone") return TriggerWhen::UnitsInZone;
    return TriggerWhen::None;
}

TriggerThen thenOf(const std::string& s) {
    if (s == "win") return TriggerThen::Win;
    if (s == "lose") return TriggerThen::Lose;
    if (s == "message") return TriggerThen::Message;
    return TriggerThen::None;
}

std::string whenName(TriggerWhen w) {
    switch (w) {
        case TriggerWhen::Time: return "time";
        case TriggerWhen::ZoneEntered: return "zone_entered";
        case TriggerWhen::UnitsInZone: return "units_in_zone";
        default: return "none";
    }
}

std::string thenName(TriggerThen t) {
    switch (t) {
        case TriggerThen::Win: return "win";
        case TriggerThen::Lose: return "lose";
        case TriggerThen::Message: return "message";
        default: return "none";
    }
}

}  // namespace

tl::expected<Mission, LoadError> loadMission(const std::string& path) {
    auto loaded = loadJsonFile(path);
    if (!loaded) return tl::unexpected(loaded.error());
    const json::Value& root = *loaded;
    Mission out;
    out.sourcePath = path;

    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        std::string field = "mission";
        auto extract = [&](const char* marker, const char* name) {
            const std::size_t mlen = std::string(marker).size();
            const std::size_t pos = msg.find(marker);
            if (pos == std::string::npos) return;
            std::size_t b = pos + mlen;
            while (b < msg.size() && msg[b] == ' ') ++b;
            const std::size_t start = b;
            while (b < msg.size() && msg[b] >= '0' && msg[b] <= '9') ++b;
            field = name;
            if (b > start) field += "[" + msg.substr(start, b - start) + "]";
        };
        extract("зоны", "zones");
        extract("зона", "zones");
        extract("триггер", "triggers");
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    if (!root.isObject()) return bad(path + ": ожидался объект");

    if (const json::Value* v = root.find("id"))
        out.id = v->asString(out.id);
    if (const json::Value* v = root.find("name"))
        out.name = v->asString(out.name);
    if (const json::Value* v = root.find("human"))
        out.human = v->asInt(out.human);
    if (const json::Value* v = root.find("briefing"))
        out.briefing = v->asString(out.briefing);

    if (const json::Value* zones = root.find("zones")) {
        if (zones->isArray()) {
            out.zones.clear();
            for (const json::Value& z : zones->items()) {
                Zone zone;
                if (const json::Value* v = z.find("id")) zone.id = v->asInt(zone.id);
                if (const json::Value* v = z.find("name")) zone.name = v->asString();
                if (const json::Value* v = z.find("x")) zone.x = v->asInt();
                if (const json::Value* v = z.find("y")) zone.y = v->asInt();
                if (const json::Value* v = z.find("w")) zone.w = v->asInt(1);
                if (const json::Value* v = z.find("h")) zone.h = v->asInt(1);
                if (const json::Value* v = z.find("side")) zone.side = v->asInt(-1);
                if (zone.w <= 0 || zone.h <= 0)
                    return bad(path + ": у зоны " + std::to_string(zone.id) +
                           " неположительный размер");
                for (const Zone& other : out.zones)
                    if (other.id == zone.id)
                        return bad(path + ": зона " + std::to_string(zone.id) +
                               " повторяется");
                out.zones.push_back(zone);
            }
        }
    }

    if (const json::Value* trs = root.find("triggers")) {
        if (trs->isArray()) {
            out.triggers.clear();
            for (const json::Value& t : trs->items()) {
                Trigger tr;
                if (const json::Value* v = t.find("id")) tr.id = v->asInt(tr.id);
                if (const json::Value* v = t.find("name")) tr.name = v->asString();
                if (const json::Value* v = t.find("when")) {
                    const std::string when = v->asString();
                    tr.when = whenOf(when);
                    if (tr.when == TriggerWhen::None && !when.empty())
                        tr.whenRaw = when;
                }
                if (const json::Value* v = t.find("then")) {
                    const std::string then = v->asString();
                    tr.then = thenOf(then);
                    if (tr.then == TriggerThen::None && !then.empty())
                        tr.thenRaw = then;
                }
                if (const json::Value* v = t.find("zone")) tr.zone = v->asInt(-1);
                if (const json::Value* v = t.find("side")) tr.side = v->asInt(-1);
                if (const json::Value* v = t.find("count")) tr.count = v->asInt(1);
                if (const json::Value* v = t.find("ticks")) tr.ticks = v->asInt(0);
                if (const json::Value* v = t.find("text")) tr.text = v->asString();
                if (tr.zone >= 0) {
                    bool found = false;
                    for (const Zone& zone : out.zones)
                        if (zone.id == tr.zone) found = true;
                    if (!found)
                        return bad(path + ": триггер " + std::to_string(tr.id) +
                               " ссылается на неизвестную зону " +
                               std::to_string(tr.zone));
                }
                out.triggers.push_back(tr);
            }
        }
    }
    return out;
}


std::string dumpMission(const Mission& m) {
    json::Value root;
    root.type = json::Value::Type::Object;

    auto add = [&root](const std::string& key, json::Value value) {
        root.obj.emplace_back(key, std::move(value));
    };
    auto str = [](const std::string& s) {
        json::Value v;
        v.type = json::Value::Type::String;
        v.str = s;
        return v;
    };
    auto num = [](int n) {
        json::Value v;
        v.type = json::Value::Type::Number;
        v.num = double(n);
        return v;
    };

    add("version", num(1));
    add("id", str(m.id));
    add("name", str(m.name));
    add("human", num(m.human));
    add("briefing", str(m.briefing));

    json::Value zones;
    zones.type = json::Value::Type::Array;
    for (const Zone& z : m.zones) {
        json::Value item;
        item.type = json::Value::Type::Object;
        item.obj.emplace_back("id", num(z.id));
        item.obj.emplace_back("name", str(z.name));
        item.obj.emplace_back("x", num(z.x));
        item.obj.emplace_back("y", num(z.y));
        item.obj.emplace_back("w", num(z.w));
        item.obj.emplace_back("h", num(z.h));
        item.obj.emplace_back("side", num(z.side));
        zones.arr.push_back(std::move(item));
    }
    add("zones", std::move(zones));

    json::Value triggers;
    triggers.type = json::Value::Type::Array;
    for (const Trigger& t : m.triggers) {
        json::Value item;
        item.type = json::Value::Type::Object;
        item.obj.emplace_back("id", num(t.id));
        item.obj.emplace_back("name", str(t.name));
        item.obj.emplace_back(
            "when",
            str(t.when == TriggerWhen::None && !t.whenRaw.empty()
                    ? t.whenRaw
                    : whenName(t.when)));
        item.obj.emplace_back(
            "then",
            str(t.then == TriggerThen::None && !t.thenRaw.empty()
                    ? t.thenRaw
                    : thenName(t.then)));
        item.obj.emplace_back("zone", num(t.zone));
        item.obj.emplace_back("side", num(t.side));
        item.obj.emplace_back("count", num(t.count));
        item.obj.emplace_back("ticks", num(t.ticks));
        item.obj.emplace_back("text", str(t.text));
        triggers.arr.push_back(std::move(item));
    }
    add("triggers", std::move(triggers));

    return json::dump(root) + "\n";
}

bool isSafeMissionId(const std::string& id) {
    if (id.empty() || id == "." || id == "..") return false;
    if (id.find_first_of("/\\") != std::string::npos) return false;
    if (id.back() == '.' || id.back() == ' ') return false;
    return isSafeRelativePath(id);
}

}  // namespace br
