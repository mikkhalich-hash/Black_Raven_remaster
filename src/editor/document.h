// editor/document — состояние редактируемого документа и история команд.
//
// Документ владеет картой, действующей миссией и путём к внешнему файлу
// миссии. История хранит полные снимки документа: для редактора с картами
// до 256x256 это десятки-сотни килобайт, зато отмена всегда возвращает
// точное состояние, включая пустой список юнитов, свойства и dirty.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/map.h"
#include "core/mission.h"

namespace ed {

class EditorDocument {
public:
    br::MapData map;
    br::Mission mission;
    std::string missionPath;   // внешняя missions/<id>.json; пусто — секция карты
    std::string mapPath;       // открытый файл карты
    std::string outPath;       // куда сохранять по Ctrl+S
    std::string currentFile;   // для строки состояния
    std::string status;
    bool dirty = false;
    bool missionDirty = false; // менялась действующая внешняя миссия

    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    std::size_t undoDepth() const { return undo_.size(); }
    std::size_t redoDepth() const { return redo_.size(); }

    // Заменить документ после загрузки/создания карты и очистить историю.
    void reset(br::MapData newMap, br::Mission newMission,
               std::string newMissionPath);

    // Начать жест (протяжка кистью). Несколько изменений внутри жеста
    // образуют одну команду отмены.
    void beginBatch();
    void endBatch();

    // Обязательно вызывать ДО изменения map/mission. Повторные вызовы в
    // одном жесте не создают новых снимков.
    void change();

    bool undo();
    bool redo();
    void markSaved() { dirty = false; }

    // Меняет сторону игрока в действующей миссии и в секции карты.
    // Для внешней миссии окончательная запись идёт в missionPath.
    void setMissionHuman(int human);

private:
    struct Snapshot {
        br::MapData map;
        br::Mission mission;
        std::string missionPath;
        bool dirty = false;
        bool missionDirty = false;
    };

    Snapshot snapshot() const;
    void restore(Snapshot s);
    void pushUndo(Snapshot before);

    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    bool batchActive_ = false;
    bool batchChanged_ = false;
    Snapshot batchBefore_;
};

}  // namespace ed
