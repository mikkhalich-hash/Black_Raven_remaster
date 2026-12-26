#include "resedit/spellbook_document.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <set>

#include "core/file_io.h"
#include "core/spells.h"

namespace re {
namespace {

br::json::Value numberValue(int value) {
    br::json::Value v(br::json::Value::Type::Number);
    v.num = double(value);
    return v;
}

br::json::Value stringValue(std::string value) {
    br::json::Value v(br::json::Value::Type::String);
    v.str = std::move(value);
    return v;
}

br::json::Value* field(br::json::Value& object, const std::string& key) {
    if (!object.isObject()) return nullptr;
    for (auto& entry : object.obj)
        if (entry.first == key) return &entry.second;
    return nullptr;
}

void put(br::json::Value& object, const char* key, br::json::Value value) {
    if (br::json::Value* existing = field(object, key)) {
        *existing = std::move(value);
        return;
    }
    object.obj.emplace_back(key, std::move(value));
}

const char* effectName(br::SpellEffect effect) {
    switch (effect) {
        case br::SpellEffect::Summon: return "summon";
        case br::SpellEffect::Rain: return "rain";
        case br::SpellEffect::Tornado: return "tornado";
        case br::SpellEffect::Heal: return "heal";
        case br::SpellEffect::Reveal: return "reveal";
        case br::SpellEffect::Aura: return "aura";
        case br::SpellEffect::Crystal: return "crystal";
        case br::SpellEffect::Raise: return "raise";
        default: return "none";
    }
}

bool hasSpellReference(const br::json::Value& node, int spellId) {
    if (node.isArray()) {
        for (const br::json::Value& item : node.arr)
            if (hasSpellReference(item, spellId)) return true;
    } else if (node.isObject()) {
        const br::json::Value* kind = node.find("kind");
        const br::json::Value* arg = node.find("arg");
        if (kind && kind->asString() == "spell" && arg &&
            arg->asInt(-1) == spellId)
            return true;
        for (const auto& entry : node.obj)
            if (hasSpellReference(entry.second, spellId)) return true;
    }
    return false;
}

std::string timestampName() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d_%H%M%S", &local);
    return text;
}

bool readBytes(const std::string& path, std::string& out) {
    std::FILE* file = br::openFileUtf8(path, "rb");
    if (!file) return false;
    out.clear();
    char buffer[8192];
    std::size_t count = 0;
    while ((count = std::fread(buffer, 1, sizeof buffer, file)) > 0)
        out.append(buffer, count);
    const bool failed = std::ferror(file) != 0;
    std::fclose(file);
    return !failed;
}

}  // namespace

bool SpellBookDocument::load(const std::string& root, std::string& error) {
    error.clear();
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    path = assetsRoot + "/data/spells.json";
    std::string parseError;
    if (!br::json::parseFile(path, doc, parseError)) {
        error = parseError.empty() ? "не прочитать " + path : parseError;
        return false;
    }
    auto loaded = br::loadSpells(path);
    if (!loaded) {
        error = br::formatError(loaded.error());
        return false;
    }
    startMana = loaded->startMana;
    maxMana = loaded->maxMana;
    regenPeriod = loaded->regenPeriod;
    spells.clear();
    const br::json::Value* list = doc.find("spells");
    if (!list || !list->isArray()) {
        error = "spells.json: нет массива spells";
        return false;
    }
    for (std::size_t i = 0; i < loaded->spells.size(); ++i)
        spells.push_back({int(i), loaded->spells[i]});
    if (list->arr.size() < loaded->spells.size()) {
        error = "spells.json: массив spells короче загруженных записей";
        return false;
    }
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    return true;
}

bool SpellBookDocument::writeSpell(br::json::Value& object,
                                   const br::SpellDef& data) {
    if (!object.isObject()) return false;
    put(object, "id", numberValue(data.id));
    put(object, "name", stringValue(data.name));
    put(object, "caster", stringValue(data.caster));
    put(object, "mana", numberValue(data.mana));
    put(object, "min_mana", numberValue(data.minMana));
    put(object, "range", numberValue(data.range));
    put(object, "target", stringValue(data.target));
    put(object, "effect", stringValue(effectName(data.effect)));
    put(object, "summon_type", numberValue(data.summonType));
    put(object, "summon_hp", numberValue(data.summonHp));
    put(object, "summon_ttl", numberValue(data.summonTtl));
    put(object, "radius", numberValue(data.radius));
    put(object, "damage", numberValue(data.damage));
    put(object, "damage_random", numberValue(data.damageRandom));
    put(object, "ticks", numberValue(data.ticks));
    put(object, "period", numberValue(data.period));
    put(object, "duration", numberValue(data.duration));
    put(object, "heal_max", numberValue(data.healMax));
    put(object, "heal_cost_per_hp", numberValue(data.healCostPerHp));
    put(object, "reveal_radius", numberValue(data.revealRadius));
    put(object, "aura_radius", numberValue(data.auraRadius));
    put(object, "aura_damage", numberValue(data.auraDamage));
    put(object, "mana_per_skeleton", numberValue(data.manaPerSkeleton));
    put(object, "drop_count", numberValue(data.dropCount));
    put(object, "stars_count", numberValue(data.starsCount));
    return true;
}

SpellBookDocument::Snapshot SpellBookDocument::snapshot() const {
    return Snapshot{doc, spells, startMana, maxMana, regenPeriod, dirty_};
}

void SpellBookDocument::restore(const Snapshot& value) {
    doc = value.doc;
    spells = value.spells;
    startMana = value.startMana;
    maxMana = value.maxMana;
    regenPeriod = value.regenPeriod;
    dirty_ = value.dirty;
}

void SpellBookDocument::remember() {
    undo_.push_back(snapshot());
    if (undo_.size() > 64) undo_.erase(undo_.begin());
    redo_.clear();
}

bool SpellBookDocument::setMana(int start, int max, int regen,
                                std::string& error) {
    error.clear();
    if (start < 0 || max <= 0 || start > max || regen < 0) {
        error = "мана: нужно 0 <= start <= max и max > 0, regen >= 0";
        return false;
    }
    if (startMana == start && maxMana == max && regenPeriod == regen)
        return true;
    remember();
    startMana = start;
    maxMana = max;
    regenPeriod = regen;
    put(doc, "start_mana", numberValue(start));
    put(doc, "max_mana", numberValue(max));
    put(doc, "regen_period", numberValue(regen));
    dirty_ = true;
    return true;
}

bool SpellBookDocument::setSpell(int index, const br::SpellDef& data,
                                 std::string& error) {
    error.clear();
    if (index < 0 || index >= int(spells.size())) {
        error = "неизвестное заклинание";
        return false;
    }
    SpellRecord& record = spells[std::size_t(index)];
    if (record.data.id != data.id) {
        error = "id заклинания менять нельзя";
        return false;
    }
    if (data.effect == br::SpellEffect::None) {
        error = "неизвестный effect";
        return false;
    }
    if (data.mana < 0 || data.mana > maxMana) {
        error = "mana вне 0..max_mana";
        return false;
    }
    if (data.healMax < 0 || data.healCostPerHp <= 0) {
        error = "heal_max >= 0 и heal_cost_per_hp > 0";
        return false;
    }
    br::json::Value* list = field(doc, "spells");
    if (!list || !list->isArray() || record.jsonIndex < 0 ||
        record.jsonIndex >= int(list->arr.size())) {
        error = "объект spells.json повреждён";
        return false;
    }
    remember();
    record.data = data;
    writeSpell(list->arr[std::size_t(record.jsonIndex)], data);
    dirty_ = true;
    return true;
}

int SpellBookDocument::cloneSpell(int sourceIndex, std::string& error) {
    error.clear();
    if (sourceIndex < 0 || sourceIndex >= int(spells.size())) {
        error = "неизвестное исходное заклинание";
        return -1;
    }
    std::set<int> used;
    for (const SpellRecord& record : spells) used.insert(record.data.id);
    int newId = -1;
    for (int id = 0; id <= 255; ++id)
        if (!used.count(id)) {
            newId = id;
            break;
        }
    if (newId < 0) {
        error = "нет свободного id 0..255";
        return -1;
    }
    br::json::Value* list = field(doc, "spells");
    const SpellRecord& source = spells[std::size_t(sourceIndex)];
    if (!list || !list->isArray() || source.jsonIndex < 0 ||
        source.jsonIndex >= int(list->arr.size()) ||
        !list->arr[std::size_t(source.jsonIndex)].isObject()) {
        error = "объект исходного заклинания повреждён";
        return -1;
    }
    br::json::Value copy = list->arr[std::size_t(source.jsonIndex)];
    SpellRecord record;
    record.jsonIndex = int(list->arr.size());
    record.data = source.data;
    record.data.id = newId;
    record.data.name += " (копия)";
    if (!writeSpell(copy, record.data)) {
        error = "не записать копию заклинания";
        return -1;
    }
    remember();
    list = field(doc, "spells");
    list->arr.push_back(std::move(copy));
    spells.push_back(std::move(record));
    dirty_ = true;
    return int(spells.size()) - 1;
}

std::string SpellBookDocument::referenceReason(int index) const {
    if (index < 0 || index >= int(spells.size())) return "неизвестное заклинание";
    const int id = spells[std::size_t(index)].data.id;
    if (id == 16 || id == 19)
        return "id используется жёстко в sim_magic.cpp";
    br::json::Value menu;
    std::string error;
    if (br::json::parseFile(assetsRoot + "/data/unit_menu.json", menu, error)) {
        if (hasSpellReference(menu, id))
            return "есть кнопка kind=spell в unit_menu.json";
    }
    return {};
}

bool SpellBookDocument::eraseSpell(int index, std::string& error) {
    error.clear();
    if (index < 0 || index >= int(spells.size())) {
        error = "неизвестное заклинание";
        return false;
    }
    const std::string reason = referenceReason(index);
    if (!reason.empty()) {
        error = "заклинание " +
                std::to_string(spells[std::size_t(index)].data.id) +
                " используется: " + reason;
        return false;
    }
    br::json::Value* list = field(doc, "spells");
    const int jsonIndex = spells[std::size_t(index)].jsonIndex;
    if (!list || !list->isArray() || jsonIndex < 0 ||
        jsonIndex >= int(list->arr.size())) {
        error = "объект spells.json повреждён";
        return false;
    }
    remember();
    list->arr.erase(list->arr.begin() + jsonIndex);
    spells.erase(spells.begin() + index);
    for (SpellRecord& record : spells)
        if (record.jsonIndex > jsonIndex) --record.jsonIndex;
    dirty_ = true;
    return true;
}

std::vector<std::string> SpellBookDocument::validate() const {
    std::vector<std::string> issues;
    if (maxMana <= 0)
        issues.push_back("Ошибка: max_mana должен быть больше нуля");
    if (startMana < 0 || startMana > maxMana)
        issues.push_back("Ошибка: start_mana вне 0..max_mana");
    if (regenPeriod < 0)
        issues.push_back("Ошибка: regen_period отрицателен");
    if (spells.empty()) issues.push_back("Ошибка: книга заклинаний пуста");
    std::set<int> ids;
    for (const SpellRecord& record : spells) {
        const br::SpellDef& spell = record.data;
        if (spell.id < 0 || spell.id > 255)
            issues.push_back("Ошибка: id заклинания вне 0..255");
        if (!ids.insert(spell.id).second)
            issues.push_back("Ошибка: повторяется spell id " +
                             std::to_string(spell.id));
        if (spell.mana < 0 || spell.mana > maxMana)
            issues.push_back("Ошибка: spell " + std::to_string(spell.id) +
                             ": mana вне 0..max_mana");
        if (spell.minMana < 0 || spell.minMana > spell.mana)
            issues.push_back("Предупреждение: spell " +
                             std::to_string(spell.id) +
                             ": min_mana больше mana или отрицателен");
        if (spell.effect == br::SpellEffect::None)
            issues.push_back("Ошибка: spell " + std::to_string(spell.id) +
                             ": неизвестный effect");
        if (spell.healMax < 0 || spell.healCostPerHp <= 0)
            issues.push_back("Ошибка: spell " + std::to_string(spell.id) +
                             ": heal_max/heal_cost_per_hp");
        if (spell.target != "self" && spell.target != "point" &&
            spell.target != "unit")
            issues.push_back("Предупреждение: spell " +
                             std::to_string(spell.id) +
                             ": неизвестный target " + spell.target);
        if (spell.effect == br::SpellEffect::Summon && spell.summonType < 0)
            issues.push_back("Предупреждение: spell " +
                             std::to_string(spell.id) + ": summon без типа");
    }
    return issues;
}

bool SpellBookDocument::save(std::string& error) {
    error.clear();
    if (!dirty_) return true;
    const std::vector<std::string> issues = validate();
    for (const std::string& issue : issues)
        if (issue.rfind("Ошибка:", 0) == 0) {
            error = issue;
            return false;
        }
    const std::string text = br::json::dump(doc) + "\n";
    const std::string checkPath = path + ".resedit_check.json";
    {
        std::FILE* check = br::openFileUtf8(checkPath, "wb");
        if (!check) {
            error = "не открыть временный файл проверки spells.json";
            return false;
        }
        const bool wrote = std::fwrite(text.data(), 1, text.size(), check) ==
                           text.size();
        const bool closed = std::fclose(check) == 0;
        if (!wrote || !closed) {
            std::remove(checkPath.c_str());
            error = "не записать временный файл проверки spells.json";
            return false;
        }
    }
    auto loaded = br::loadSpells(checkPath);
    std::remove(checkPath.c_str());
    if (!loaded) {
        error = br::formatError(loaded.error());
        return false;
    }
    std::string old;
    if (!readBytes(path, old)) {
        error = "не прочитать заменяемый spells.json";
        return false;
    }
    const std::filesystem::path assets(assetsRoot);
    const std::string stamp = timestampName();
    std::filesystem::path backupRoot =
        assets.parent_path() / "saves" / "resedit_backups" / stamp;
    for (int suffix = 1; std::filesystem::exists(backupRoot); ++suffix)
        backupRoot = assets.parent_path() / "saves" / "resedit_backups" /
                     (stamp + "_" + std::to_string(suffix));
    std::error_code ec;
    std::filesystem::create_directories(backupRoot, ec);
    if (ec) {
        error = "не создать папку резервных копий";
        return false;
    }
    const std::string backup =
        (backupRoot / "assets" / "data" / "spells.json").generic_string();
    std::filesystem::create_directories(
        std::filesystem::path(backup).parent_path(), ec);
    if (ec || !br::writeFileAtomicallyUtf8(backup, old, &error)) {
        error = "не сделать резервную копию spells.json";
        return false;
    }
    if (!br::writeFileAtomicallyUtf8(path, text, &error)) {
        (void)br::writeFileAtomicallyUtf8(path, old);
        return false;
    }
    dirty_ = false;
    undo_.clear();
    redo_.clear();
    return true;
}

bool SpellBookDocument::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot());
    const Snapshot previous = undo_.back();
    undo_.pop_back();
    restore(previous);
    return true;
}

bool SpellBookDocument::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot());
    const Snapshot next = redo_.back();
    redo_.pop_back();
    restore(next);
    return true;
}

}  // namespace re
