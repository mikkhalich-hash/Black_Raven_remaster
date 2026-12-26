// resedit/unit_rules_document — редактор характеристик units.json.
//
// Модель покрывает все используемые поля units.json, сохраняя неизвестные
// поля и структуру исходного JSON. Изменение — снимок выбранного юнита.
#pragma once

#include <string>
#include <vector>

#include "core/json.h"

namespace re {

struct UnitSoundConfig {
    bool hasAttack = false;
    int attack = 0;
    bool hasShot = false;
    int shot = 0;
    std::vector<int> impact;

    bool operator==(const UnitSoundConfig& other) const = default;
};

struct UnitRuleData {
    std::string name;
    std::string role;
    std::string attackType;
    std::string note;
    std::string hireCostSource;
    bool hasHireCostSource = false;

    int health = 0;
    int mana = 0;
    int attack = 0;
    int defense = 0;
    int sight = 0;
    int scan = 0;
    int guardScan = 0;
    int strikeTicks = -1;
    int afterStrikeTicks = 0;
    int attackRange = 1;
    int vision = 2;

    int hireTicks = 100;
    int hireCost = 0;
    bool hasHireWood = false;
    int hireWood = 0;

    bool hasShotDamage = false;
    int shotDamage = 0;
    bool hasAttackProjectile = false;
    int attackProjectile = 0;

    int corpseView = 0;
    int corpseRotTicks = 0;
    bool leavesCorpse = true;
    bool hasCarryWood = false;
    int carryWood = 0;
    bool hasCarryMoney = false;
    int carryMoney = 0;
    std::vector<std::string> requiredBuildings;
    UnitSoundConfig sounds;
    bool hasRaiseDead = false;
    int raiseMana = 60;
    int raiseRange = 1;

    bool operator==(const UnitRuleData& other) const = default;
};

struct UnitRuleRecord {
    int jsonIndex = -1;
    int id = 0;
    UnitRuleData data;
    UnitRuleData saved;
    bool fresh = false;
};

class UnitRulesDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool save(std::string& error);
    bool dirty() const;

    bool setData(int unitIndex, const UnitRuleData& data, std::string& error);
    bool resetUnit(int unitIndex);
    int cloneUnit(int sourceIndex, int newId, std::string& error);
    bool eraseUnit(int unitIndex, std::string& error);
    std::vector<std::string> validate() const;

    void beginGesture(int unitIndex, const std::string& label);
    void endGesture();
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    int lastHistoryUnit() const { return lastHistoryUnit_; }

    std::string assetsRoot;
    std::string unitsPath;
    std::string buildingsPath;
    br::json::Value doc;
    std::vector<UnitRuleRecord> units;

private:
    struct Snapshot {
        int unitIndex = -1;
        UnitRuleData data;
        std::string label;
    };
    Snapshot snapshot(int unitIndex) const;
    void restore(const Snapshot& snapshot);
    bool syncDocument();

    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    bool gestureActive_ = false;
    bool structuralDirty_ = false;
    int gestureUnit_ = -1;
    bool gestureChanged_ = false;
    Snapshot gestureBefore_;
    int lastHistoryUnit_ = -1;
};

}  // namespace re
