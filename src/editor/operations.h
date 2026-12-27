// editor/operations — доменные операции редактирования карты.
//
// Здесь нет SDL и интерфейса: каждую операцию можно проверить без окна.
// Операция сначала проверяет допустимость, затем одним изменением документа
// создаёт команду отмены.
#pragma once

#include <string>
#include <vector>

#include "core/content.h"
#include "editor/document.h"

namespace ed {

struct ValidationIssue {
    bool error = false;
    std::string text;
};

int buildingSizeForTile(int tile);
// Можно ли выбирать/рисовать тайл в слое местности: без центров/рамок
// зданий и без кадров анимации (они служебные, не кисти).
bool isTerrainPaintableTile(int tile);
// Устанавливает данные для палитры текущего набора (nullptr — вернуть
// историческое правило по номерам). Вызывается после загрузки Content.
void setTerrainPaletteContext(const br::Content* content);
bool resizeMap(EditorDocument& doc, int newWidth, int newHeight,
               int fillTile = 1, std::string* error = nullptr);

bool paintCell(EditorDocument& doc, int x, int y, int tile);
bool floodFill(EditorDocument& doc, int x, int y, int tile);
bool pasteTiles(EditorDocument& doc, int x, int y, int w, int h,
                const std::vector<std::uint16_t>& tiles,
                std::string* error = nullptr);

bool placeUnit(EditorDocument& doc, const br::Content& content, int x, int y,
               int type, int owner, std::string* error = nullptr);
bool eraseUnit(EditorDocument& doc, int x, int y);
bool setUnitProperties(EditorDocument& doc, int x, int y, int level,
                       int direction, std::string* error = nullptr);

bool placeBuilding(EditorDocument& doc, const br::Content& content,
                   int cx, int cy, int tile, int size,
                   std::string* error = nullptr);
bool eraseBuilding(EditorDocument& doc, int x, int y);

// --- Миссия: зоны и триггеры ---
// Все функции проверяют данные до doc.change(); при ошибке документ не
// меняется. Индексы — позиции в doc.mission.zones/triggers.
int zoneIndexAt(const br::Mission& mission, int x, int y);
int addZone(EditorDocument& doc, const br::Zone& zone, std::string* error = nullptr);
bool updateZone(EditorDocument& doc, int index, const br::Zone& zone,
                std::string* error = nullptr);
bool removeZone(EditorDocument& doc, int index, std::string* error = nullptr);
bool setZoneSide(EditorDocument& doc, int index, int side,
                 std::string* error = nullptr);

int addTrigger(EditorDocument& doc, const br::Trigger& trigger,
               std::string* error = nullptr);
bool updateTrigger(EditorDocument& doc, int index, const br::Trigger& trigger,
                   std::string* error = nullptr);
bool removeTrigger(EditorDocument& doc, int index);
// Копирует триггер с новым id (имя получает пометку «копия»); новую
// команду отмены создаёт через addTrigger(). Возвращает новый индекс.
int duplicateTrigger(EditorDocument& doc, int index,
                     std::string* error = nullptr);

// Неизвестный when/then из более нового файла: показывается только для
// чтения и сохраняется через whenRaw/thenRaw без потери.
bool triggerReadOnly(const br::Trigger& trigger);
std::string triggerConditionText(const br::Trigger& trigger);
std::string triggerActionText(const br::Trigger& trigger);
std::string triggerSummary(const br::Trigger& trigger);

// Проверяет структурную и семантическую целостность карты. Ошибки должны
// блокировать запись, предупреждения показываются пользователю.
std::vector<ValidationIssue> validateDocument(const br::Content& content,
                                               const EditorDocument& doc);
// Проверка только зон и триггеров (без обхода карты). Ошибки блокируют
// сохранение; предупреждения показывают неизвестные типы, дубли, конфликты,
// неиспользуемые зоны и время триггеров, которое наступает после
// завершающего условие по времени.
std::vector<ValidationIssue> validateScenario(const br::Mission& mission,
                                               const br::MapData& map);

}  // namespace ed
