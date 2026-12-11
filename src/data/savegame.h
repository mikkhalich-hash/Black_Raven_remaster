// data/savegame — сохранение и загрузка состояния игры в JSON.
//
// Формат: обёртка {format, crc, payload}. CRC32 считается по каноническому
// тексту payload (json::dump), поэтому сохраняется целостность и видно
// повреждение файла. В payload лежит всё, что нужно для продолжения боя:
// карта (тайлы), юниты со всеми полями, здания с очередью найма, ресурсы,
// технологии, триггеры, заклинания и параметры ИИ.
//
// Зависимости: core (sim, content, map, resources), core/json.h.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/content.h"
#include "core/fog.h"
#include "core/sim.h"

namespace br {
namespace data {

// Сохраняет состояние. Content нужен для карты (тайлы) и для списка
// триггеров/цен ресурсов.
//
// Выход: пустая строка при успехе; иначе текст ошибки.
std::string saveGame(const SimState& state, const Content& content,
                     const std::string& path,
                     const FogState* fog = nullptr,
                     const std::vector<int>* groups = nullptr,
                     const std::string& screenshot = std::string());

// Загружает состояние. Побочные эффекты: меняет content.map.tiles,
// content.buildings и content.buildingMask (карта могла измениться за бой).
//
// Выход: пустая строка при успехе; иначе текст ошибки.
std::string loadGame(SimState& state, Content& content,
                     const std::string& path, FogState* fog = nullptr,
                     std::vector<int>* groups = nullptr);

// CRC32 (IEEE 802.3) — для проверки целостности сейва.
std::uint32_t crc32(const std::string& data);

// --- 2 быстрых и 8 основных слотов сохранения ---

constexpr int kMainSaveSlots = 8;
constexpr int kQuickSaveSlots = 2;

struct SaveSlotInfo {
    std::string path;
    std::string title;
    bool exists = false;
    bool isQuick = false;
    bool isLatestQuick = false;
    int tick = 0;
    // Метаданные для списка сохранений (пункты «уровень/дата/время/скриншот»).
    std::string levelName;    // название уровня из сейва
    std::string campaign;     // human / kung
    int levelNumber = 0;      // номер миссии
    int playerSide = -1;      // за кого играли (0 — люди, 1 — кунги)
    std::int64_t savedAt = 0; // время сохранения (unix, сек)
    std::string screenshot;   // путь к миниатюре, если есть
};

std::string mainSavePath(int index);

std::string quickSaveRotate(const SimState& state, const Content& content,
                            const FogState* fog,
                            const std::vector<int>* groups,
                            std::string* outUsedPath = nullptr);

std::string quickLoadLatest(SimState& state, Content& content, FogState* fog,
                            std::vector<int>* groups,
                            std::string* outUsedPath = nullptr);

std::vector<SaveSlotInfo> listSaveSlots();

}  // namespace data
}  // namespace br
