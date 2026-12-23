#include "editor/document.h"

#include <utility>

#include "core/json.h"

namespace ed {

namespace {

constexpr std::size_t kHistoryLimit = 100;

// Меняет числовое поле в JSON, сохраняя остальные поля секции карты.
void patchNumber(std::string& text, const char* key, int value) {
    br::json::Value root;
    std::string err;
    if (!br::json::parse(text, root, err) || !root.isObject()) return;
    bool found = false;
    for (auto& kv : root.obj) {
        if (kv.first != key) continue;
        kv.second.type = br::json::Value::Type::Number;
        kv.second.num = double(value);
        found = true;
        break;
    }
    if (!found) {
        br::json::Value v;
        v.type = br::json::Value::Type::Number;
        v.num = double(value);
        root.obj.emplace_back(key, std::move(v));
    }
    text = br::json::dump(root);
}

}  // namespace

EditorDocument::Snapshot EditorDocument::snapshot() const {
    return Snapshot{map, mission, missionPath, dirty, missionDirty};
}

void EditorDocument::restore(Snapshot s) {
    map = std::move(s.map);
    mission = std::move(s.mission);
    missionPath = std::move(s.missionPath);
    dirty = s.dirty;
    missionDirty = s.missionDirty;
}

void EditorDocument::reset(br::MapData newMap, br::Mission newMission,
                           std::string newMissionPath) {
    map = std::move(newMap);
    mission = std::move(newMission);
    missionPath = std::move(newMissionPath);
    undo_.clear();
    redo_.clear();
    batchActive_ = false;
    batchChanged_ = false;
    dirty = false;
    missionDirty = false;
}

void EditorDocument::beginBatch() {
    if (batchActive_) return;
    batchActive_ = true;
    batchChanged_ = false;
    batchBefore_ = snapshot();
}

void EditorDocument::endBatch() {
    batchActive_ = false;
    batchChanged_ = false;
}

void EditorDocument::pushUndo(Snapshot before) {
    undo_.push_back(std::move(before));
    if (undo_.size() > kHistoryLimit) undo_.erase(undo_.begin());
    redo_.clear();
}

void EditorDocument::change() {
    if (batchActive_) {
        if (!batchChanged_) {
            pushUndo(batchBefore_);
            batchChanged_ = true;
        }
    } else {
        Snapshot before = snapshot();
        // dirty после правки — новое состояние; снимок хранит прежнее.
        pushUndo(std::move(before));
    }
    dirty = true;
}

bool EditorDocument::undo() {
    if (undo_.empty()) return false;
    batchActive_ = false;
    batchChanged_ = false;
    Snapshot current = snapshot();
    Snapshot previous = std::move(undo_.back());
    undo_.pop_back();
    restore(std::move(previous));
    redo_.push_back(std::move(current));
    return true;
}

bool EditorDocument::redo() {
    if (redo_.empty()) return false;
    batchActive_ = false;
    batchChanged_ = false;
    Snapshot current = snapshot();
    Snapshot next = std::move(redo_.back());
    redo_.pop_back();
    restore(std::move(next));
    undo_.push_back(std::move(current));
    return true;
}

void EditorDocument::setMissionHuman(int human) {
    mission.human = human;
    missionDirty = true;
    // Секцию карты держим согласованной для совместимости со старыми
    // инструментами; действующий файл внешней миссии сохраняет FileOps.
    patchNumber(map.missionJson, "human", human);
}

}  // namespace ed
