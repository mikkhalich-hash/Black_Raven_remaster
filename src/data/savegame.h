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
#include "core/error.h"
#include "core/expected.h"
#include "core/fog.h"
#include "core/json.h"
#include "core/sim.h"

namespace br {
namespace data {

// Версии формата сейва. Writer пишет текущую, loader читает обе.
inline constexpr const char* kSaveFormatV1 = "blackraven.save/1";
inline constexpr const char* kSaveFormatV2 = "blackraven.save/2";

// Сохраняет состояние. Content нужен для карты (тайлы) и для списка
// триггеров/цен ресурсов.
//
// Выход: пустая строка при успехе; иначе текст ошибки.
[[nodiscard]] tl::expected<void, LoadError> saveGame(
    const SimState& state, const Content& content, const std::string& path,
    const FogState* fog = nullptr,
    const std::vector<int>* groups = nullptr,
    const std::string& screenshot = std::string());

// Загружает состояние. Побочные эффекты: меняет content.map.tiles,
// content.buildings и content.buildingMask (карта могла измениться за бой).
//
// Выход: пустая строка при успехе; иначе текст ошибки.
[[nodiscard]] tl::expected<void, LoadError> loadGame(
    SimState& state, Content& content, const std::string& path,
    FogState* fog = nullptr, std::vector<int>* groups = nullptr);

// CRC32 (IEEE 802.3) — для проверки целостности сейва.
std::uint32_t crc32(const std::string& data);

// Проверяет конверт сейва: формат (v1/v2), наличие payload и CRC.
// Используется loadGame и listSaveSlots; payload не мигрирует.
[[nodiscard]] tl::expected<void, LoadError> validateSaveEnvelope(
    const json::Value& root, const std::string& path);

// --- 2 быстрых и 8 основных слотов сохранения ---

constexpr int kMainSaveSlots = 8;
constexpr int kQuickSaveSlots = 2;

struct SaveSlotInfo {
    std::string path;
    std::string title;
    bool exists = false;
    bool isQuick = false;
    bool isLatestQuick = false;
    // Слот существует, но не читается (битый JSON/формат/CRC).
    bool broken = false;
    std::string error;  // formatError(...) для broken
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

[[nodiscard]] tl::expected<std::string, LoadError> quickSaveRotate(
    const SimState& state, const Content& content, const FogState* fog,
    const std::vector<int>* groups);

[[nodiscard]] tl::expected<std::string, LoadError> quickLoadLatest(
    SimState& state, Content& content, FogState* fog,
    std::vector<int>* groups);

std::vector<SaveSlotInfo> listSaveSlots();

// Самый свежий существующий исправный сейв среди быстрых и основных слотов.
// Сравнение по meta.savedAt; при равенстве — по большему tick, затем по
// пути слота. Если сохранений нет — exists == false.
SaveSlotInfo latestSaveSlot();
// То же для готового списка слотов (без обращения к диску); удобно для тестов.
SaveSlotInfo latestSaveSlotFrom(const std::vector<SaveSlotInfo>& slots);

// Удаляет файл сохранения (и связанный screenshot, если он есть).
// path должен быть получен из listSaveSlots; произвольные пути не удаляются.
bool deleteSaveSlot(const std::string& path,
                    const std::string& screenshot = std::string());

}  // namespace data
}  // namespace br
