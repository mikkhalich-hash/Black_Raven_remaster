#include "editor/operations.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

#include "core/path.h"
#include "core/sprites.h"
#include "core/units.h"

namespace ed {

namespace {

const br::Content* gPaletteContent = nullptr;

bool inside(const br::MapData& map, int x, int y) {
    return x >= 0 && y >= 0 && x < map.width && y < map.height;
}

std::size_t cellIndex(const br::MapData& map, int x, int y) {
    return std::size_t(y) * std::size_t(map.width) + std::size_t(x);
}

void footprint(int cx, int cy, int size, int& x0, int& y0, int& x1, int& y1) {
    x0 = cx - 1;
    y0 = cy - 1;
    x1 = cx + ((size >= 3) ? 1 : 0);
    y1 = cy + ((size >= 3) ? 1 : 0);
}

// Коды каймы для конкретной клетки блока; -1 — клетка центра.
int borderTile(int cx, int cy, int size, int x, int y) {
    if (x == cx && y == cy) return -1;
    const int dx = x - cx;
    const int dy = y - cy;
    if (size >= 3) {
        static const int kRim[3][3] = {
            {121, 122, 123}, {120, -1, 124}, {127, 126, 125}};
        return kRim[dy + 1][dx + 1];
    }
    if (dx == -1 && dy == -1) return 121;
    if (dx == 0 && dy == -1) return 122;
    if (dx == -1 && dy == 0) return 120;
    return -2;
}

bool fail(std::string* error, const std::string& text) {
    if (error) *error = text;
    return false;
}

}  // namespace

int buildingSizeForTile(int tile) {
    if (tile < 78 || tile > 112) return 0;
    return tile <= 107 ? 3 : 2;
}

bool isTerrainPaintableTile(int tile) {
    if (tile < 0 || tile > 65535) return false;
    if (gPaletteContent) {
        const br::Content& content = *gPaletteContent;
        if (content.tileAnimations.isAnimationFrame(content.tilesetId, tile))
            return false;
        const br::TerrainRange* range =
            br::terrainFor(content.terrain, tile);
        if (range && range->hasPalette) return range->palette;
    }
    if (tile >= 78 && tile <= 112) return false;   // центры зданий
    if (tile >= 113 && tile <= 127) return false;  // кадры анимации/кайма
    if (tile >= 128 && tile <= 382) return false;  // кадры зданий
    return true;
}

void setTerrainPaletteContext(const br::Content* content) {
    gPaletteContent = content;
}

bool resizeMap(EditorDocument& doc, int newWidth, int newHeight, int fillTile,
               std::string* error) {
    if (newWidth < 8 || newWidth > 256 || newHeight < 8 ||
        newHeight > 256)
        return fail(error, "размер карты должен быть в 8..256");
    if (fillTile < 0 || fillTile > 65535)
        return fail(error, "тайл заполнения вне 0..65535");
    if (newWidth == doc.map.width && newHeight == doc.map.height) return true;
    if (newWidth < doc.map.width || newHeight < doc.map.height) {
        for (const br::UnitRecord& u : doc.map.units) {
            if (u.x >= newWidth || u.y >= newHeight)
                return fail(error, "при уменьшении за границей остаётся юнит");
        }
        std::vector<char> mask;
        for (const br::BuildingBlock& b :
             br::collectBuildings(doc.map, &mask)) {
            const int hi = b.size >= 3 ? 1 : 0;
            if (b.cx - 1 < 0 || b.cy - 1 < 0 ||
                b.cx + hi >= newWidth || b.cy + hi >= newHeight)
                return fail(error,
                            "при уменьшении за границей остаётся здание");
        }
        for (const br::Zone& z : doc.mission.zones) {
            if (z.x + z.w > newWidth || z.y + z.h > newHeight)
                return fail(error,
                            "при уменьшении за границей остаётся зона");
        }
    }
    const int oldW = doc.map.width;
    const int oldH = doc.map.height;
    std::vector<std::uint16_t> tiles(
        std::size_t(newWidth) * std::size_t(newHeight),
        std::uint16_t(fillTile));
    const int copyW = std::min(oldW, newWidth);
    const int copyH = std::min(oldH, newHeight);
    for (int y = 0; y < copyH; ++y)
        for (int x = 0; x < copyW; ++x)
            tiles[std::size_t(y) * std::size_t(newWidth) + x] =
                doc.map.tiles[std::size_t(y) * oldW + x];
    doc.change();
    doc.map.width = std::uint16_t(newWidth);
    doc.map.height = std::uint16_t(newHeight);
    doc.map.tiles = std::move(tiles);
    return true;
}

namespace {

int nextId(const std::vector<int>& ids) {
    int best = 0;
    for (int id : ids) best = std::max(best, id);
    return best + 1;
}

bool validateZone(const br::Mission& mission, const br::MapData& map,
                  const br::Zone& z, int ignoreIndex, std::string* error) {
    if (z.id < 0) return fail(error, "id зоны не может быть отрицательным");
    if (z.id > 100000) return fail(error, "id зоны слишком велик");
    if (z.w <= 0 || z.h <= 0)
        return fail(error, "размер зоны должен быть больше нуля");
    if (z.x < 0 || z.y < 0 || z.x + z.w > map.width ||
        z.y + z.h > map.height)
        return fail(error, "зона выходит за границы карты");
    if (z.side < -1 || z.side > 3)
        return fail(error, "сторона зоны вне -1..3");
    for (int i = 0; i < int(mission.zones.size()); ++i) {
        if (i != ignoreIndex && mission.zones[std::size_t(i)].id == z.id)
            return fail(error, "id зоны уже занят");
    }
    return true;
}

bool validateTrigger(const br::Mission& mission, const br::Trigger& t,
                     int ignoreIndex, std::string* error) {
    if (t.id < 0 || t.id > 100000)
        return fail(error, "недопустимый id триггера");
    for (int i = 0; i < int(mission.triggers.size()); ++i) {
        if (i != ignoreIndex && mission.triggers[std::size_t(i)].id == t.id)
            return fail(error, "id триггера уже занят");
    }
    const bool unknownWhen =
        t.when == br::TriggerWhen::None && !t.whenRaw.empty();
    const bool unknownThen =
        t.then == br::TriggerThen::None && !t.thenRaw.empty();
    if (t.when == br::TriggerWhen::None && !unknownWhen)
        return fail(error, "не задано условие триггера");
    if (t.then == br::TriggerThen::None && !unknownThen)
        return fail(error, "не задано действие триггера");
    // Неизвестный тип из более нового файла — только чтение. Не считаем
    // его ошибкой и не перепроверяем семантику, чтобы не потерять данные.
    if (unknownWhen || unknownThen) return true;
    if (t.side < -1 || t.side > 3)
        return fail(error, "сторона триггера вне -1..3");
    if (t.count < 1 || t.count > 100000)
        return fail(error, "количество юнитов вне 1..100000");
    if (t.ticks < 0 || t.ticks > 100000000)
        return fail(error, "время триггера вне допустимого диапазона");
    if (t.when == br::TriggerWhen::Time && t.ticks <= 0)
        return fail(error, "для условия по времени нужны ticks > 0");
    if (t.when != br::TriggerWhen::Time) {
        if (t.zone < 0) return fail(error, "для условия зоны нужна зона");
        bool found = false;
        for (const br::Zone& z : mission.zones)
            if (z.id == t.zone) found = true;
        if (!found) return fail(error, "триггер ссылается на неизвестную зону");
    }
    return true;
}

}  // namespace

int zoneIndexAt(const br::Mission& mission, int x, int y) {
    for (int i = int(mission.zones.size()) - 1; i >= 0; --i)
        if (mission.zones[std::size_t(i)].contains(x, y)) return i;
    return -1;
}

int addZone(EditorDocument& doc, const br::Zone& zone, std::string* error) {
    br::Zone z = zone;
    if (z.id < 0) {
        std::vector<int> ids;
        for (const br::Zone& existing : doc.mission.zones)
            ids.push_back(existing.id);
        z.id = nextId(ids);
    }
    if (!validateZone(doc.mission, doc.map, z, -1, error)) return -1;
    doc.change();
    doc.missionDirty = true;
    doc.mission.zones.push_back(z);
    return int(doc.mission.zones.size()) - 1;
}

bool updateZone(EditorDocument& doc, int index, const br::Zone& zone,
                std::string* error) {
    if (index < 0 || index >= int(doc.mission.zones.size()))
        return fail(error, "зона не выбрана");
    if (!validateZone(doc.mission, doc.map, zone, index, error)) return false;
    doc.change();
    doc.missionDirty = true;
    doc.mission.zones[std::size_t(index)] = zone;
    return true;
}

bool removeZone(EditorDocument& doc, int index, std::string* error) {
    if (index < 0 || index >= int(doc.mission.zones.size()))
        return fail(error, "зона не выбрана");
    const int id = doc.mission.zones[std::size_t(index)].id;
    for (const br::Trigger& t : doc.mission.triggers) {
        if (t.zone == id)
            return fail(error, "зона используется триггером " +
                               std::to_string(t.id));
    }
    doc.change();
    doc.missionDirty = true;
    doc.mission.zones.erase(doc.mission.zones.begin() + std::ptrdiff_t(index));
    return true;
}

bool setZoneSide(EditorDocument& doc, int index, int side,
                 std::string* error) {
    if (index < 0 || index >= int(doc.mission.zones.size()))
        return fail(error, "зона не выбрана");
    if (side < -1 || side > 3) return fail(error, "сторона вне -1..3");
    doc.change();
    doc.missionDirty = true;
    doc.mission.zones[std::size_t(index)].side = side;
    return true;
}

int addTrigger(EditorDocument& doc, const br::Trigger& trigger,
               std::string* error) {
    br::Trigger t = trigger;
    if (t.id < 0) {
        std::vector<int> ids;
        for (const br::Trigger& existing : doc.mission.triggers)
            ids.push_back(existing.id);
        t.id = nextId(ids);
    }
    if (!validateTrigger(doc.mission, t, -1, error)) return -1;
    doc.change();
    doc.missionDirty = true;
    doc.mission.triggers.push_back(t);
    return int(doc.mission.triggers.size()) - 1;
}

bool updateTrigger(EditorDocument& doc, int index, const br::Trigger& trigger,
                   std::string* error) {
    if (index < 0 || index >= int(doc.mission.triggers.size()))
        return fail(error, "триггер не выбран");
    br::Trigger t = trigger;
    if (t.id < 0) t.id = doc.mission.triggers[std::size_t(index)].id;
    if (!validateTrigger(doc.mission, t, index, error)) return false;
    doc.change();
    doc.missionDirty = true;
    doc.mission.triggers[std::size_t(index)] = std::move(t);
    return true;
}

bool removeTrigger(EditorDocument& doc, int index) {
    if (index < 0 || index >= int(doc.mission.triggers.size())) return false;
    doc.change();
    doc.missionDirty = true;
    doc.mission.triggers.erase(doc.mission.triggers.begin() +
                               std::ptrdiff_t(index));
    return true;
}

bool triggerReadOnly(const br::Trigger& trigger) {
    return (trigger.when == br::TriggerWhen::None &&
            !trigger.whenRaw.empty()) ||
           (trigger.then == br::TriggerThen::None &&
            !trigger.thenRaw.empty());
}

std::string triggerConditionText(const br::Trigger& trigger) {
    switch (trigger.when) {
        case br::TriggerWhen::Time:
            return "время " + std::to_string(trigger.ticks);
        case br::TriggerWhen::ZoneEntered: {
            std::string text = "вход в зону " +
                               std::to_string(trigger.zone);
            if (trigger.side >= 0)
                text += ", сторона " +
                        std::to_string(trigger.side);
            return text;
        }
        case br::TriggerWhen::UnitsInZone: {
            std::string text =
                "юнитов в зоне " + std::to_string(trigger.zone) +
                " >= " + std::to_string(trigger.count > 0
                                              ? trigger.count
                                              : 1);
            if (trigger.side >= 0)
                text += ", сторона " +
                        std::to_string(trigger.side);
            return text;
        }
        default:
            return trigger.whenRaw.empty()
                       ? "не задано"
                       : "неизвестно: " + trigger.whenRaw;
    }
}

std::string triggerActionText(const br::Trigger& trigger) {
    switch (trigger.then) {
        case br::TriggerThen::Win: return "победа";
        case br::TriggerThen::Lose: return "поражение";
        case br::TriggerThen::Message: return "сообщение";
        default:
            return trigger.thenRaw.empty()
                       ? "не задано"
                       : "неизвестно: " + trigger.thenRaw;
    }
}

std::string triggerSummary(const br::Trigger& trigger) {
    return triggerConditionText(trigger) + " -> " +
           triggerActionText(trigger);
}

int duplicateTrigger(EditorDocument& doc, int index, std::string* error) {
    if (index < 0 || index >= int(doc.mission.triggers.size())) {
        if (error) *error = "триггер не выбран";
        return -1;
    }
    const br::Trigger& original =
        doc.mission.triggers[std::size_t(index)];
    br::Trigger copy = original;
    copy.id = -1;
    copy.name = original.name.empty()
                    ? "копия триггера " + std::to_string(original.id)
                    : original.name + " (копия)";
    copy.fired = false;
    return addTrigger(doc, copy, error);
}

bool paintCell(EditorDocument& doc, int x, int y, int tile) {
    if (!inside(doc.map, x, y) || tile < 0 || tile > 65535) return false;
    if (!isTerrainPaintableTile(tile)) return false;
    const std::size_t i = cellIndex(doc.map, x, y);
    const auto value = std::uint16_t(tile);
    if (doc.map.tiles[i] == value) return true;
    doc.change();
    doc.map.tiles[i] = value;
    return true;
}

bool floodFill(EditorDocument& doc, int x, int y, int tile) {
    if (!inside(doc.map, x, y) || tile < 0 || tile > 65535) return false;
    if (!isTerrainPaintableTile(tile)) return false;
    const std::uint16_t from = doc.map.tile(std::uint16_t(x),
                                            std::uint16_t(y));
    const std::uint16_t to = std::uint16_t(tile);
    if (from == to) return true;
    std::vector<char> seen(doc.map.tiles.size(), 0);
    std::vector<int> queue;
    queue.push_back(y * int(doc.map.width) + x);
    std::vector<std::size_t> cells;
    cells.reserve(256);
    while (!queue.empty()) {
        const int packed = queue.back();
        queue.pop_back();
        const int cx = packed % doc.map.width;
        const int cy = packed / doc.map.width;
        const std::size_t i = cellIndex(doc.map, cx, cy);
        if (seen[i] || doc.map.tiles[i] != from) continue;
        seen[i] = 1;
        cells.push_back(i);
        static const int kDx[4] = {1, -1, 0, 0};
        static const int kDy[4] = {0, 0, 1, -1};
        for (int d = 0; d < 4; ++d) {
            const int nx = cx + kDx[d];
            const int ny = cy + kDy[d];
            if (inside(doc.map, nx, ny))
                queue.push_back(ny * int(doc.map.width) + nx);
        }
    }
    doc.change();
    for (std::size_t i : cells) doc.map.tiles[i] = to;
    return true;
}

bool pasteTiles(EditorDocument& doc, int x, int y, int w, int h,
                const std::vector<std::uint16_t>& tiles, std::string* error) {
    if (w <= 0 || h <= 0 ||
        tiles.size() != std::size_t(w) * std::size_t(h))
        return fail(error, "неверный размер буфера обмена");
    if (x < 0 || y < 0 || x + w > doc.map.width ||
        y + h > doc.map.height)
        return fail(error, "вставка не помещается в карту");
    for (std::uint16_t tile : tiles)
        if (!isTerrainPaintableTile(int(tile)))
            return fail(error, "в буфере есть служебные тайлы зданий или анимации");
    doc.change();
    for (int dy = 0; dy < h; ++dy)
        for (int dx = 0; dx < w; ++dx)
            doc.map.tiles[cellIndex(doc.map, x + dx, y + dy)] =
                tiles[std::size_t(dy) * std::size_t(w) + std::size_t(dx)];
    return true;
}

bool placeUnit(EditorDocument& doc, const br::Content& content, int x, int y,
               int type, int owner, std::string* error) {
    if (!inside(doc.map, x, y)) return fail(error, "клетка вне карты");
    if (owner < 0 || owner > 3) return fail(error, "сторона юнита вне 0..3");
    if (!content.catalog.byId(type))
        return fail(error, "неизвестный тип юнита " + std::to_string(type));
    for (const br::UnitRecord& u : doc.map.units) {
        if (u.x == x && u.y == y)
            return fail(error, "клетка уже занята юнитом");
    }
    std::vector<char> buildingMask;
    br::collectBuildings(doc.map, &buildingMask);
    if (!buildingMask.empty() &&
        buildingMask[cellIndex(doc.map, x, y)] != 0)
        return fail(error, "нельзя ставить юнита внутрь здания");
    const br::PathGrid grid = br::makePathGrid(doc.map, content.terrain);
    if (!grid.free(x, y))
        return fail(error, "клетка непроходима для юнита");

    doc.change();
    br::UnitRecord u;
    u.owner = std::uint8_t(owner);
    u.type = std::uint8_t(type);
    u.x = std::uint8_t(x);
    u.y = std::uint8_t(y);
    doc.map.units.push_back(u);
    return true;
}

bool eraseUnit(EditorDocument& doc, int x, int y) {
    for (std::size_t i = 0; i < doc.map.units.size(); ++i) {
        const br::UnitRecord& u = doc.map.units[i];
        if (u.x != x || u.y != y) continue;
        doc.change();
        doc.map.units.erase(doc.map.units.begin() + std::ptrdiff_t(i));
        return true;
    }
    return false;
}

bool setUnitProperties(EditorDocument& doc, int x, int y, int level,
                       int direction, std::string* error) {
    if (level < 0 || level > 255)
        return fail(error, "уровень юнита вне 0..255");
    if (direction < 0 || direction > 7)
        return fail(error, "направление юнита вне 0..7");
    for (br::UnitRecord& u : doc.map.units) {
        if (u.x != x || u.y != y) continue;
        doc.change();
        u.level = std::uint8_t(level);
        u.direction = std::uint8_t(direction);
        return true;
    }
    return fail(error, "в клетке нет юнита");
}

bool placeBuilding(EditorDocument& doc, const br::Content& content,
                   int cx, int cy, int tile, int size,
                   std::string* error) {
    const int actualSize = buildingSizeForTile(tile);
    if (actualSize == 0) return fail(error, "тайл не является зданием");
    if (size != actualSize)
        return fail(error, "размер здания не соответствует тайлу");
    const int x0 = cx - 1, y0 = cy - 1;
    const int x1 = cx + (size >= 3 ? 1 : 0);
    const int y1 = cy + (size >= 3 ? 1 : 0);
    if (x0 < 0 || y0 < 0 || x1 >= doc.map.width || y1 >= doc.map.height)
        return fail(error, "здание не помещается в границы карты");

    std::vector<char> buildingMask;
    br::collectBuildings(doc.map, &buildingMask);
    const br::PathGrid grid = br::makePathGrid(doc.map, content.terrain);
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            const std::size_t i = cellIndex(doc.map, x, y);
            if (!buildingMask.empty() && buildingMask[i] != 0)
                return fail(error, "площадка пересекает существующее здание");
            if (!grid.free(x, y))
                return fail(error, "под зданием непроходимый тайл");
            for (const br::UnitRecord& u : doc.map.units) {
                if (u.x == x && u.y == y)
                    return fail(error, "на площадке стоит юнит");
            }
        }
    }

    doc.change();
    br::placeBuildingTiles(doc.map, tile, size, cx, cy);
    return true;
}

bool eraseBuilding(EditorDocument& doc, int x, int y) {
    if (!inside(doc.map, x, y)) return false;
    int cx = 0;
    int cy = 0;
    if (!br::buildingCenterAt(doc.map, x, y, &cx, &cy)) return false;
    const int tile = doc.map.tile(std::uint16_t(cx), std::uint16_t(cy));
    const int size = buildingSizeForTile(tile);
    if (size == 0) return false;
    int x0, y0, x1, y1;
    footprint(cx, cy, size, x0, y0, x1, y1);
    doc.change();
    for (int yy = y0; yy <= y1; ++yy) {
        for (int xx = x0; xx <= x1; ++xx) {
            if (!inside(doc.map, xx, yy)) continue;
            doc.map.tiles[cellIndex(doc.map, xx, yy)] = 1;
        }
    }
    return true;
}

std::vector<ValidationIssue> validateScenario(const br::Mission& mission,
                                               const br::MapData& map) {
    std::vector<ValidationIssue> issues;
    auto error = [&](std::string s) {
        issues.push_back(ValidationIssue{true, std::move(s)});
    };
    auto warning = [&](std::string s) {
        issues.push_back(ValidationIssue{false, std::move(s)});
    };
    for (int i = 0; i < int(mission.zones.size()); ++i) {
        std::string err;
        if (!validateZone(mission, map, mission.zones[std::size_t(i)], i,
                          &err))
            error("зона " + std::to_string(i) + ": " + err);
    }
    for (int i = 0; i < int(mission.triggers.size()); ++i) {
        std::string err;
        if (!validateTrigger(mission, mission.triggers[std::size_t(i)], i,
                             &err))
            error("триггер " + std::to_string(i) + ": " + err);
    }
    for (int i = 0; i < int(mission.triggers.size()); ++i) {
        const br::Trigger& t = mission.triggers[std::size_t(i)];
        if (t.when == br::TriggerWhen::None && !t.whenRaw.empty())
            warning("триггер " + std::to_string(i) +
                    ": неизвестное условие \"" + t.whenRaw +
                    "\" — только чтение");
        if (t.then == br::TriggerThen::None && !t.thenRaw.empty())
            warning("триггер " + std::to_string(i) +
                    ": неизвестное действие \"" + t.thenRaw +
                    "\" — только чтение");
        if (t.then == br::TriggerThen::Message && t.text.empty())
            warning("триггер " + std::to_string(i) +
                    ": сообщение без текста");
    }
    for (int i = 0; i < int(mission.zones.size()); ++i) {
        const br::Zone& z = mission.zones[std::size_t(i)];
        bool used = false;
        for (const br::Trigger& t : mission.triggers)
            if (t.zone == z.id) used = true;
        if (!used)
            warning("зона " + std::to_string(i) + " (id " +
                    std::to_string(z.id) +
                    ") не используется ни одним триггером");
    }
    auto sameCondition = [](const br::Trigger& a,
                            const br::Trigger& b) {
        if (a.when == br::TriggerWhen::None ||
            b.when == br::TriggerWhen::None || a.when != b.when)
            return false;
        if (a.when == br::TriggerWhen::Time) return a.ticks == b.ticks;
        if (a.zone != b.zone || a.side != b.side) return false;
        if (a.when == br::TriggerWhen::UnitsInZone)
            return a.count == b.count;
        return true;
    };
    for (int i = 0; i < int(mission.triggers.size()); ++i) {
        for (int j = i + 1; j < int(mission.triggers.size()); ++j) {
            const br::Trigger& a = mission.triggers[std::size_t(i)];
            const br::Trigger& b = mission.triggers[std::size_t(j)];
            if (!sameCondition(a, b)) continue;
            const bool conflict =
                (a.then == br::TriggerThen::Win &&
                 b.then == br::TriggerThen::Lose) ||
                (a.then == br::TriggerThen::Lose &&
                 b.then == br::TriggerThen::Win);
            if (conflict)
                warning("триггеры " + std::to_string(i) + " и " +
                        std::to_string(j) +
                        ": одинаковое условие, но действия «победа» и "
                        "«поражение» противоречат друг другу");
            else
                warning("триггеры " + std::to_string(i) + " и " +
                        std::to_string(j) + ": одинаковое условие");
        }
    }
    for (int i = 0; i < int(mission.triggers.size()); ++i) {
        const br::Trigger& end = mission.triggers[std::size_t(i)];
        if (end.when != br::TriggerWhen::Time ||
            (end.then != br::TriggerThen::Win &&
             end.then != br::TriggerThen::Lose))
            continue;
        for (int j = 0; j < int(mission.triggers.size()); ++j) {
            if (j == i) continue;
            const br::Trigger& later =
                mission.triggers[std::size_t(j)];
            if (later.when != br::TriggerWhen::Time ||
                triggerReadOnly(later) ||
                later.ticks <= end.ticks)
                continue;
            warning("триггер " + std::to_string(j) + ": время " +
                    std::to_string(later.ticks) +
                    " наступает позже завершающего триггера " +
                    std::to_string(i) + " (" +
                    std::to_string(end.ticks) +
                    "); он может не сработать");
        }
    }
    return issues;
}

std::vector<ValidationIssue> validateDocument(const br::Content& content,
                                               const EditorDocument& doc) {
    std::vector<ValidationIssue> issues;
    auto error = [&](std::string s) {
        issues.push_back(ValidationIssue{true, std::move(s)});
    };
    auto warning = [&](std::string s) {
        issues.push_back(ValidationIssue{false, std::move(s)});
    };

    const br::MapData& map = doc.map;
    if (map.width < 8 || map.height < 8 || map.width > 256 ||
        map.height > 256) {
        error("недопустимый размер карты");
        return issues;
    }
    if (map.tiles.size() != std::size_t(map.width) * map.height) {
        error("число тайлов не совпадает с размерами карты");
        return issues;
    }
    if (map.units.size() > 0xFFFFu) error("слишком много юнитов");

    const br::PathGrid grid = br::makePathGrid(map, content.terrain);
    std::vector<char> buildingMask;
    const std::vector<br::BuildingBlock> blocks =
        br::collectBuildings(map, &buildingMask);
    std::vector<std::uint8_t> overlap(map.tiles.size(), 0);

    for (const br::UnitRecord& u : map.units) {
        if (!inside(map, u.x, u.y)) {
            error("юнит вне карты: (" + std::to_string(u.x) + "," +
                  std::to_string(u.y) + ")");
            continue;
        }
        if (!content.catalog.byId(u.type))
            error("неизвестный тип юнита " + std::to_string(u.type) +
                  " в (" + std::to_string(u.x) + "," + std::to_string(u.y) +
                  ")");
        if (u.owner > 3) error("владелец юнита вне 0..3");
        if (!buildingMask.empty() &&
            buildingMask[cellIndex(map, u.x, u.y)] != 0)
            warning("юнит стоит внутри здания: (" + std::to_string(u.x) +
                    "," + std::to_string(u.y) + ")");
        if (!grid.free(u.x, u.y))
            warning("юнит стоит на непроходимой клетке: (" +
                    std::to_string(u.x) + "," + std::to_string(u.y) + ")");
    }
    for (std::size_t i = 0; i < map.units.size(); ++i) {
        for (std::size_t j = i + 1; j < map.units.size(); ++j) {
            if (map.units[i].x == map.units[j].x &&
                map.units[i].y == map.units[j].y) {
                warning("несколько юнитов в клетке (" +
                        std::to_string(map.units[i].x) + "," +
                        std::to_string(map.units[i].y) + ")");
            }
        }
    }

    for (const br::BuildingBlock& b : blocks) {
        const int tile = map.tile(std::uint16_t(b.cx), std::uint16_t(b.cy));
        int x0, y0, x1, y1;
        footprint(b.cx, b.cy, b.size, x0, y0, x1, y1);
        if (x0 < 0 || y0 < 0 || x1 >= map.width || y1 >= map.height) {
            error("здание выходит за границы карты в (" +
                  std::to_string(b.cx) + "," + std::to_string(b.cy) + ")");
            continue;
        }
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const std::size_t i = cellIndex(map, x, y);
                if (++overlap[i] > 1)
                    error("площадки зданий пересекаются в (" +
                          std::to_string(x) + "," + std::to_string(y) + ")");
                const int want = borderTile(b.cx, b.cy, b.size, x, y);
                const int got = map.tiles[i];
                if (want == -2 ||
                    (want == -1 ? got != tile : got != want)) {
                    warning("повреждена кайма здания в (" +
                            std::to_string(x) + "," + std::to_string(y) + ")");
                }
            }
        }
    }
    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            const int t = map.tile(std::uint16_t(x), std::uint16_t(y));
            if (t >= 120 && t <= 127 &&
                !br::buildingCenterAt(map, x, y, nullptr, nullptr))
                warning("осиротевшая кайма здания в (" + std::to_string(x) +
                        "," + std::to_string(y) + ")");
        }
    }
    const std::vector<ValidationIssue> scenarioIssues =
        validateScenario(doc.mission, map);
    issues.insert(issues.end(), scenarioIssues.begin(),
                  scenarioIssues.end());
    return issues;
}

}  // namespace ed
