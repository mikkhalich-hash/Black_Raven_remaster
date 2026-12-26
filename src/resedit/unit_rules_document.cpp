#include "resedit/unit_rules_document.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <set>
#include <string>
#include <utility>

#include "core/error.h"
#include "core/file_io.h"
#include "core/rules.h"

namespace re {
namespace {

constexpr std::size_t kHistoryLimit = 64;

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

br::json::Value boolValue(bool value) {
    br::json::Value v(br::json::Value::Type::Bool);
    v.b = value;
    return v;
}

br::json::Value* mutableFind(br::json::Value& value, const std::string& key) {
    if (!value.isObject()) return nullptr;
    for (auto& entry : value.obj)
        if (entry.first == key) return &entry.second;
    return nullptr;
}

void setValue(br::json::Value& obj, const std::string& key,
              br::json::Value value) {
    for (auto& entry : obj.obj) {
        if (entry.first == key) {
            entry.second = std::move(value);
            return;
        }
    }
    obj.obj.emplace_back(key, std::move(value));
}

void eraseValue(br::json::Value& obj, const std::string& key) {
    obj.obj.erase(
        std::remove_if(obj.obj.begin(), obj.obj.end(),
                       [&](const auto& entry) { return entry.first == key; }),
        obj.obj.end());
}

br::json::Value* ensureObject(br::json::Value& parent, const std::string& key) {
    br::json::Value* value = mutableFind(parent, key);
    if (!value) {
        setValue(parent, key, br::json::Value(br::json::Value::Type::Object));
        value = mutableFind(parent, key);
    }
    if (value && !value->isObject()) {
        *value = br::json::Value(br::json::Value::Type::Object);
    }
    return value;
}

int fieldInt(const br::json::Value& obj, const char* key, int fallback) {
    const br::json::Value* value = obj.find(key);
    return value ? value->asInt(fallback) : fallback;
}

std::string fieldStr(const br::json::Value& obj, const char* key) {
    const br::json::Value* value = obj.find(key);
    return value ? value->asString() : std::string();
}

bool optionalInt(const br::json::Value& obj, const char* key, int& out) {
    const br::json::Value* value = obj.find(key);
    if (!value || value->type != br::json::Value::Type::Number) return false;
    out = value->asInt(out);
    return true;
}

std::string timestampName() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d_%H%M%S", &local);
    return buf;
}

bool readBytes(const std::string& path, std::string& out) {
    std::FILE* f = br::openFileUtf8(path, "rb");
    if (!f) return false;
    out.clear();
    char chunk[8192];
    std::size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        out.append(chunk, n);
    const bool failed = std::ferror(f) != 0;
    std::fclose(f);
    return !failed;
}

std::string objectError(int unitId, const std::string& message) {
    return "юнит " + std::to_string(unitId) + ": " + message;
}

bool validateData(int id, const UnitRuleData& data, std::string& error) {
    if (data.name.empty()) {
        error = objectError(id, "пустое имя");
        return false;
    }
    if (data.health <= 0) {
        error = objectError(id, "health должен быть > 0");
        return false;
    }
    if (data.defense < 0 || data.defense > 4) {
        error = objectError(id, "defense должен быть 0..4");
        return false;
    }
    if (data.mana < 0 || data.attack < 0 || data.sight < 0 ||
        data.scan < 0 || data.guardScan < 0 || data.attackRange < 0 ||
        data.vision < 0 || data.hireTicks < 0 || data.hireCost < 0) {
        error = objectError(id, "отрицательное значение характеристики");
        return false;
    }
    if (data.attackType != "none" && data.attackType != "melee" &&
        data.attackType != "bow" && data.attackType != "siege" &&
        data.attackType != "spell") {
        error = objectError(id, "неизвестный attack_type");
        return false;
    }
    for (const std::string& requirement : data.requiredBuildings)
        if (requirement.empty()) {
            error = objectError(id, "пустое имя в requires");
            return false;
        }
    for (int sound : data.sounds.impact)
        if (sound < 0) {
            error = objectError(id, "отрицательный звук в sounds.impact");
            return false;
        }
    if (data.hasRaiseDead &&
        (data.raiseMana < 0 || data.raiseRange < 0)) {
        error = objectError(id, "raise_dead: mana/range не могут быть < 0");
        return false;
    }
    return true;
}

}  // namespace

bool UnitRulesDocument::load(const std::string& root, std::string& error) {
    error.clear();
    units.clear();
    undo_.clear();
    redo_.clear();
    gestureActive_ = false;
    gestureChanged_ = false;
    structuralDirty_ = false;
    assetsRoot = root;
    while (!assetsRoot.empty() &&
           (assetsRoot.back() == '/' || assetsRoot.back() == '\\'))
        assetsRoot.pop_back();
    unitsPath = assetsRoot + "/data/units.json";
    buildingsPath = assetsRoot + "/data/buildings.json";
    std::string parseError;
    if (!br::json::parseFile(unitsPath, doc, parseError)) {
        error = parseError.empty() ? ("не прочитать " + unitsPath) : parseError;
        return false;
    }
    if (!doc.isObject()) {
        error = unitsPath + ": ожидался объект верхнего уровня";
        return false;
    }
    const br::json::Value* list = doc.find("units");
    if (!list || !list->isArray()) {
        error = unitsPath + ": нет массива units";
        return false;
    }
    for (std::size_t i = 0; i < list->arr.size(); ++i) {
        const br::json::Value& item = list->arr[i];
        if (!item.isObject()) {
            error = unitsPath + ": units[" + std::to_string(i) + "] не объект";
            return false;
        }
        UnitRuleRecord record;
        record.jsonIndex = int(i);
        record.id = fieldInt(item, "id", -1);
        UnitRuleData data;
        data.name = fieldStr(item, "name");
        data.role = fieldStr(item, "role");
        data.attackType = fieldStr(item, "attack_type");
        data.note = fieldStr(item, "note");
        data.health = fieldInt(item, "health", 0);
        data.mana = fieldInt(item, "mana", 0);
        data.attack = fieldInt(item, "attack", 0);
        data.defense = fieldInt(item, "defense", 0);
        data.sight = fieldInt(item, "sight", 0);
        data.scan = fieldInt(item, "scan", 0);
        data.guardScan = fieldInt(item, "guard_scan", 0);
        data.strikeTicks = fieldInt(item, "strike_ticks", -1);
        data.afterStrikeTicks = fieldInt(item, "after_strike_ticks", 0);
        data.attackRange = fieldInt(item, "attack_range", 1);
        data.vision = fieldInt(item, "vision", 2);
        data.hireTicks = fieldInt(item, "hire_ticks", 100);
        data.hireCost = fieldInt(item, "hire_cost", 0);
        data.corpseView = fieldInt(item, "corpse_view", 0);
        data.corpseRotTicks = fieldInt(item, "corpse_rot_ticks", 0);
        const br::json::Value* leaves = item.find("leaves_corpse");
        data.leavesCorpse = leaves ? leaves->asBool(true) : true;

        data.hasHireWood = optionalInt(item, "hire_wood", data.hireWood);
        data.hasCarryWood = optionalInt(item, "carry_wood", data.carryWood);
        data.hasCarryMoney = optionalInt(item, "carry_money", data.carryMoney);
        data.hasShotDamage = optionalInt(item, "shot_damage", data.shotDamage);
        data.hasAttackProjectile =
            optionalInt(item, "attack_projectile", data.attackProjectile);
        const br::json::Value* source = item.find("hire_cost_source");
        if (source && source->type == br::json::Value::Type::String) {
            data.hasHireCostSource = true;
            data.hireCostSource = source->str;
        }
        if (const br::json::Value* requiredValue = item.find("requires");
            requiredValue && requiredValue->isArray()) {
            for (const br::json::Value& value : requiredValue->arr)
                if (value.type == br::json::Value::Type::String)
                    data.requiredBuildings.push_back(value.str);
        }
        if (const br::json::Value* sounds = item.find("sounds");
            sounds && sounds->isObject()) {
            data.sounds.hasAttack =
                optionalInt(*sounds, "attack", data.sounds.attack);
            data.sounds.hasShot =
                optionalInt(*sounds, "shot", data.sounds.shot);
            if (const br::json::Value* impact = sounds->find("impact")) {
                if (impact->isArray()) {
                    for (const br::json::Value& value : impact->arr)
                        if (value.type == br::json::Value::Type::Number)
                            data.sounds.impact.push_back(value.asInt());
                } else if (impact->type == br::json::Value::Type::Number) {
                    data.sounds.impact.push_back(impact->asInt());
                }
            }
        }
        if (const br::json::Value* raise = item.find("raise_dead");
            raise && raise->isObject()) {
            data.hasRaiseDead = true;
            data.raiseMana = fieldInt(*raise, "mana", 60);
            data.raiseRange = fieldInt(*raise, "range", 1);
        }
        record.data = data;
        record.saved = data;
        units.push_back(std::move(record));
    }
    if (units.empty()) {
        error = unitsPath + ": пустой список юнитов";
        return false;
    }
    return true;
}

bool UnitRulesDocument::dirty() const {
    if (structuralDirty_) return true;
    for (const UnitRuleRecord& unit : units)
        if (unit.fresh || !(unit.data == unit.saved)) return true;
    return false;
}

UnitRulesDocument::Snapshot UnitRulesDocument::snapshot(int unitIndex) const {
    Snapshot s;
    s.unitIndex = unitIndex;
    if (unitIndex >= 0 && unitIndex < int(units.size()))
        s.data = units[std::size_t(unitIndex)].data;
    return s;
}

void UnitRulesDocument::restore(const Snapshot& snapshot) {
    if (snapshot.unitIndex < 0 ||
        snapshot.unitIndex >= int(units.size()))
        return;
    units[std::size_t(snapshot.unitIndex)].data = snapshot.data;
}

void UnitRulesDocument::beginGesture(int unitIndex,
                                     const std::string& label) {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return;
    if (gestureActive_) {
        if (gestureUnit_ == unitIndex) return;
        endGesture();
    }
    gestureBefore_ = snapshot(unitIndex);
    gestureBefore_.label = label;
    gestureActive_ = true;
    gestureUnit_ = unitIndex;
    gestureChanged_ = false;
}

void UnitRulesDocument::endGesture() {
    if (!gestureActive_) return;
    if (gestureChanged_) {
        undo_.push_back(gestureBefore_);
        if (undo_.size() > kHistoryLimit) undo_.erase(undo_.begin());
        redo_.clear();
        lastHistoryUnit_ = gestureUnit_;
    }
    gestureActive_ = false;
    gestureChanged_ = false;
    gestureUnit_ = -1;
    gestureBefore_ = Snapshot{};
}

bool UnitRulesDocument::undo() {
    if (gestureActive_) endGesture();
    if (undo_.empty()) return false;
    Snapshot before = undo_.back();
    undo_.pop_back();
    Snapshot current = snapshot(before.unitIndex);
    restore(before);
    redo_.push_back(std::move(current));
    lastHistoryUnit_ = before.unitIndex;
    return true;
}

bool UnitRulesDocument::redo() {
    if (gestureActive_) endGesture();
    if (redo_.empty()) return false;
    Snapshot after = redo_.back();
    redo_.pop_back();
    Snapshot current = snapshot(after.unitIndex);
    restore(after);
    undo_.push_back(std::move(current));
    lastHistoryUnit_ = after.unitIndex;
    return true;
}

bool UnitRulesDocument::setData(int unitIndex, const UnitRuleData& data,
                                std::string& error) {
    error.clear();
    if (unitIndex < 0 || unitIndex >= int(units.size())) {
        error = "неизвестный юнит";
        return false;
    }
    UnitRuleRecord& unit = units[std::size_t(unitIndex)];
    if (!validateData(unit.id, data, error)) return false;
    if (unit.data == data) return true;
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Свойства юнита");
    unit.data = data;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

bool UnitRulesDocument::resetUnit(int unitIndex) {
    if (unitIndex < 0 || unitIndex >= int(units.size())) return false;
    UnitRuleRecord& unit = units[std::size_t(unitIndex)];
    const bool started = !gestureActive_ || gestureUnit_ != unitIndex;
    if (started) beginGesture(unitIndex, "Сбросить юнита");
    unit.data = unit.saved;
    gestureChanged_ = true;
    if (started) endGesture();
    return true;
}

int UnitRulesDocument::cloneUnit(int sourceIndex, int newId,
                                 std::string& error) {
    error.clear();
    if (sourceIndex < 0 || sourceIndex >= int(units.size())) {
        error = "неизвестный исходный юнит";
        return -1;
    }
    if (newId < 0 || newId >= 64) {
        error = "новый id должен быть 0..63";
        return -1;
    }
    for (const UnitRuleRecord& unit : units)
        if (unit.id == newId) {
            error = "id " + std::to_string(newId) + " уже занят";
            return -1;
        }
    br::json::Value* list = mutableFind(doc, "units");
    if (!list || !list->isArray()) {
        error = "в units.json нет массива units";
        return -1;
    }
    const UnitRuleRecord& source = units[std::size_t(sourceIndex)];
    if (source.jsonIndex < 0 ||
        source.jsonIndex >= int(list->arr.size()) ||
        !list->arr[std::size_t(source.jsonIndex)].isObject()) {
        error = "исходный объект units.json повреждён";
        return -1;
    }
    br::json::Value copy = list->arr[std::size_t(source.jsonIndex)];
    const std::string name = source.data.name + " (копия)";
    setValue(copy, "id", numberValue(newId));
    setValue(copy, "name", stringValue(name));
    list->arr.push_back(std::move(copy));
    UnitRuleRecord record;
    record.jsonIndex = int(list->arr.size()) - 1;
    record.id = newId;
    record.data = source.data;
    record.data.name = name;
    record.saved = record.data;
    record.fresh = true;
    units.push_back(std::move(record));
    structuralDirty_ = true;
    undo_.clear();
    redo_.clear();
    return int(units.size()) - 1;
}

bool UnitRulesDocument::eraseUnit(int unitIndex, std::string& error) {
    error.clear();
    if (unitIndex < 0 || unitIndex >= int(units.size())) {
        error = "неизвестный юнит";
        return false;
    }
    br::json::Value* list = mutableFind(doc, "units");
    if (!list || !list->isArray()) {
        error = "в units.json нет массива units";
        return false;
    }
    const int jsonIndex = units[std::size_t(unitIndex)].jsonIndex;
    if (jsonIndex < 0 || jsonIndex >= int(list->arr.size())) {
        error = "объект units.json повреждён";
        return false;
    }
    list->arr.erase(list->arr.begin() + jsonIndex);
    units.erase(units.begin() + unitIndex);
    for (UnitRuleRecord& unit : units)
        if (unit.jsonIndex > jsonIndex) --unit.jsonIndex;
    structuralDirty_ = true;
    undo_.clear();
    redo_.clear();
    return true;
}

std::vector<std::string> UnitRulesDocument::validate() const {
    std::vector<std::string> issues;
    std::set<int> ids;
    std::set<int> soundIds;
    std::set<int> corpseViews;
    std::set<int> projectileTypes;
    std::vector<int> typeToView;
    const auto loadReference = [&](const std::string& file,
                                   br::json::Value& value,
                                   const char* label) {
        std::string parseError;
        if (!br::json::parseFile(assetsRoot + "/data/" + file, value,
                                 parseError)) {
            issues.push_back("Предупреждение: не удалось проверить " +
                             std::string(label) + (parseError.empty() ? "" : ": " + parseError));
            return false;
        }
        return true;
    };
    br::json::Value soundsDoc;
    if (loadReference("sounds.json", soundsDoc, "sounds.json")) {
        if (const br::json::Value* effects = soundsDoc.find("effects");
            effects && effects->isArray()) {
            for (const br::json::Value& effect : effects->arr)
                if (effect.isObject()) soundIds.insert(fieldInt(effect, "id", -1));
        }
    }
    br::json::Value corpsesDoc;
    if (loadReference("corpses.json", corpsesDoc, "corpses.json")) {
        if (const br::json::Value* views = corpsesDoc.find("views");
            views && views->isArray())
            for (const br::json::Value& view : views->arr)
                if (view.isObject())
                    corpseViews.insert(fieldInt(view, "id", -1));
        if (const br::json::Value* map = corpsesDoc.find("type_to_view");
            map && map->isArray())
            for (const br::json::Value& value : map->arr)
                typeToView.push_back(value.asInt(-1));
    }
    br::json::Value effectsDoc;
    if (loadReference("effects.json", effectsDoc, "effects.json")) {
        if (const br::json::Value* projectiles =
                effectsDoc.find("projectiles");
            projectiles && projectiles->isArray())
            for (const br::json::Value& projectile : projectiles->arr)
                if (projectile.isObject())
                    projectileTypes.insert(fieldInt(projectile, "type", -1));
    }
    for (std::size_t i = 0; i < units.size(); ++i) {
        const UnitRuleRecord& unit = units[i];
        const int id = unit.id;
        if (!ids.insert(id).second)
            issues.push_back("Ошибка: повторяется id " + std::to_string(id));
        std::string error;
        if (!validateData(id, unit.data, error)) {
            issues.push_back("Ошибка: " + error);
        }
        if (std::find(unit.data.role.begin(), unit.data.role.end(), '\0') !=
            unit.data.role.end())
            issues.push_back("Ошибка: роль содержит NUL");
        if (!corpseViews.empty() &&
            corpseViews.find(unit.data.corpseView) == corpseViews.end())
            issues.push_back("Предупреждение: юнит " + std::to_string(id) +
                             " ссылается на несуществующий corpse_view " +
                             std::to_string(unit.data.corpseView));
        if (std::size_t(id) < typeToView.size() &&
            typeToView[std::size_t(id)] != unit.data.corpseView)
            issues.push_back(
                "Предупреждение: corpse_view юнита " + std::to_string(id) +
                " не совпадает с corpses.json type_to_view");
        if (!soundIds.empty()) {
            if (unit.data.sounds.hasAttack &&
                soundIds.find(unit.data.sounds.attack) == soundIds.end())
                issues.push_back("Предупреждение: юнит " +
                                 std::to_string(id) +
                                 " ссылается на несуществующий sounds.attack " +
                                 std::to_string(unit.data.sounds.attack));
            if (unit.data.sounds.hasShot &&
                soundIds.find(unit.data.sounds.shot) == soundIds.end())
                issues.push_back("Предупреждение: юнит " +
                                 std::to_string(id) +
                                 " ссылается на несуществующий sounds.shot " +
                                 std::to_string(unit.data.sounds.shot));
            for (int sound : unit.data.sounds.impact)
                if (soundIds.find(sound) == soundIds.end())
                    issues.push_back(
                        "Предупреждение: юнит " + std::to_string(id) +
                        " ссылается на несуществующий sounds.impact " +
                        std::to_string(sound));
        }
        if (!projectileTypes.empty() && unit.data.hasAttackProjectile &&
            projectileTypes.find(unit.data.attackProjectile) ==
                projectileTypes.end())
            issues.push_back(
                "Предупреждение: юнит " + std::to_string(id) +
                " ссылается на несуществующий attack_projectile " +
                std::to_string(unit.data.attackProjectile));
    }
    return issues;
}

bool UnitRulesDocument::syncDocument() {
    br::json::Value* list = mutableFind(doc, "units");
    if (!list || !list->isArray()) return false;
    for (const UnitRuleRecord& record : units) {
        if (record.jsonIndex < 0 ||
            record.jsonIndex >= int(list->arr.size()))
            return false;
        br::json::Value& obj = list->arr[std::size_t(record.jsonIndex)];
        if (!obj.isObject()) return false;
        const UnitRuleData& data = record.data;
        setValue(obj, "id", numberValue(record.id));
        setValue(obj, "name", stringValue(data.name));
        setValue(obj, "role", stringValue(data.role));
        setValue(obj, "attack_type", stringValue(data.attackType));
        setValue(obj, "note", stringValue(data.note));
        setValue(obj, "health", numberValue(data.health));
        setValue(obj, "mana", numberValue(data.mana));
        setValue(obj, "attack", numberValue(data.attack));
        setValue(obj, "defense", numberValue(data.defense));
        setValue(obj, "sight", numberValue(data.sight));
        setValue(obj, "scan", numberValue(data.scan));
        setValue(obj, "guard_scan", numberValue(data.guardScan));
        setValue(obj, "strike_ticks", numberValue(data.strikeTicks));
        setValue(obj, "after_strike_ticks",
                 numberValue(data.afterStrikeTicks));
        setValue(obj, "attack_range", numberValue(data.attackRange));
        setValue(obj, "vision", numberValue(data.vision));
        setValue(obj, "hire_ticks", numberValue(data.hireTicks));
        setValue(obj, "hire_cost", numberValue(data.hireCost));
        setValue(obj, "corpse_view", numberValue(data.corpseView));
        setValue(obj, "corpse_rot_ticks", numberValue(data.corpseRotTicks));
        setValue(obj, "leaves_corpse", boolValue(data.leavesCorpse));
        if (data.hasHireWood)
            setValue(obj, "hire_wood", numberValue(data.hireWood));
        else
            eraseValue(obj, "hire_wood");
        if (data.hasCarryWood)
            setValue(obj, "carry_wood", numberValue(data.carryWood));
        else
            eraseValue(obj, "carry_wood");
        if (data.hasCarryMoney)
            setValue(obj, "carry_money", numberValue(data.carryMoney));
        else
            eraseValue(obj, "carry_money");
        if (data.hasShotDamage)
            setValue(obj, "shot_damage", numberValue(data.shotDamage));
        else
            setValue(obj, "shot_damage", br::json::Value());
        if (data.hasAttackProjectile)
            setValue(obj, "attack_projectile",
                     numberValue(data.attackProjectile));
        else
            setValue(obj, "attack_projectile", br::json::Value());
        if (data.hasHireCostSource)
            setValue(obj, "hire_cost_source",
                     stringValue(data.hireCostSource));
        else
            eraseValue(obj, "hire_cost_source");
        br::json::Value requirements(br::json::Value::Type::Array);
        for (const std::string& requirement : data.requiredBuildings)
            requirements.arr.push_back(stringValue(requirement));
        setValue(obj, "requires", std::move(requirements));
        br::json::Value* sounds = ensureObject(obj, "sounds");
        if (!sounds) return false;
        if (data.sounds.hasAttack)
            setValue(*sounds, "attack", numberValue(data.sounds.attack));
        else
            setValue(*sounds, "attack", br::json::Value());
        if (data.sounds.hasShot)
            setValue(*sounds, "shot", numberValue(data.sounds.shot));
        else
            setValue(*sounds, "shot", br::json::Value());
        if (data.sounds.impact.empty()) {
            setValue(*sounds, "impact", br::json::Value());
        } else {
            br::json::Value impact(br::json::Value::Type::Array);
            for (int sound : data.sounds.impact)
                impact.arr.push_back(numberValue(sound));
            setValue(*sounds, "impact", std::move(impact));
        }
        if (data.hasRaiseDead) {
            br::json::Value* raise = ensureObject(obj, "raise_dead");
            if (!raise) return false;
            setValue(*raise, "mana", numberValue(data.raiseMana));
            setValue(*raise, "range", numberValue(data.raiseRange));
        } else {
            eraseValue(obj, "raise_dead");
        }
    }
    return true;
}

bool UnitRulesDocument::save(std::string& error) {
    error.clear();
    if (gestureActive_) endGesture();
    if (!dirty()) return true;
    if (!syncDocument()) {
        error = "не обновить дерево units.json";
        return false;
    }
    const std::string text = br::json::dump(doc) + "\n";

    // Тот же валидатор, которым игра читает правила. Временный файл рядом с
    // units.json не изменяет существующий документ.
    const std::string checkPath = unitsPath + ".resedit_check.json";
    std::FILE* checkFile = br::openFileUtf8(checkPath, "wb");
    if (!checkFile) {
        error = "не открыть временный файл проверки units.json";
        return false;
    }
    const bool wrote = std::fwrite(text.data(), 1, text.size(), checkFile) ==
                       text.size();
    const bool closed = std::fclose(checkFile) == 0;
    if (!wrote || !closed) {
        std::remove(checkPath.c_str());
        error = "не записать временный файл проверки units.json";
        return false;
    }
    auto loaded = br::loadRulesFiles(checkPath, buildingsPath);
    std::remove(checkPath.c_str());
    if (!loaded) {
        error = br::formatError(loaded.error());
        return false;
    }

    std::string old;
    if (!readBytes(unitsPath, old)) {
        error = "не прочитать заменяемый units.json";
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
        (backupRoot / "assets" / "data" / "units.json").generic_string();
    std::filesystem::create_directories(
        std::filesystem::path(backup).parent_path(), ec);
    if (ec || !br::writeFileAtomicallyUtf8(backup, old, &error)) {
        error = "не сделать резервную копию units.json";
        return false;
    }
    if (!br::writeFileAtomicallyUtf8(unitsPath, text, &error)) {
        (void)br::writeFileAtomicallyUtf8(unitsPath, old);
        return false;
    }
    for (UnitRuleRecord& record : units)
    {
        record.saved = record.data;
        record.fresh = false;
    }
    structuralDirty_ = false;
    return true;
}

}  // namespace re
