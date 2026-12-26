#pragma once

#include <string>
#include <vector>

#include "core/json.h"
#include "core/spells.h"

namespace re {

struct SpellRecord {
    int jsonIndex = -1;
    br::SpellDef data;
};

class SpellBookDocument {
public:
    bool load(const std::string& assetsRoot, std::string& error);
    bool save(std::string& error);
    bool dirty() const { return dirty_; }

    int startMana = 64;
    int maxMana = 240;
    int regenPeriod = 6;
    std::vector<SpellRecord> spells;
    std::string assetsRoot;
    std::string path;
    br::json::Value doc;

    bool setMana(int start, int max, int regen, std::string& error);
    bool setSpell(int index, const br::SpellDef& data, std::string& error);
    int cloneSpell(int sourceIndex, std::string& error);
    bool eraseSpell(int index, std::string& error);
    std::string referenceReason(int index) const;
    std::vector<std::string> validate() const;

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    bool undo();
    bool redo();

private:
    struct Snapshot {
        br::json::Value doc;
        std::vector<SpellRecord> spells;
        int startMana = 64;
        int maxMana = 240;
        int regenPeriod = 6;
        bool dirty = false;
    };
    Snapshot snapshot() const;
    void restore(const Snapshot& snapshot);
    void remember();
    bool writeSpell(br::json::Value& object, const br::SpellDef& data);

    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    bool dirty_ = false;
};

}  // namespace re
