// core/map — чтение и запись карты .brmap: реализация.
//
// Формат: docs/FORMATS/map.md. Числа little-endian. loadMap принимает v2/v3
// с байтовыми тайлами и v4 с uint16_t; saveMap всегда пишет v4.
//
// Зависимости: <cstdio>, <cstring>, <cstdint>, <string>, <vector>.
// Потокобезопасность: не требуется.
#include "core/map.h"
#include "core/file_io.h"

#include <cstdio>
#include <cstring>

#include "core/json.h"

namespace br {

namespace {

// Читает целое поле JSON с значением по умолчанию.
int jsonFieldInt(const json::Value& obj, const char* key, int fallback) {
    const json::Value* v = obj.find(key);
    return v ? v->asInt(fallback) : fallback;
}

// Читает строковое поле JSON.
std::string jsonFieldStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

// Разбирает секцию ZONES (id 8).
//
// Формат:
//   {"version":1,"zones":[{"id":1,"name":"...","x":0,"y":0,"w":4,"h":3,"side":-1}]}
//
// Логика: читаются только корректные записи; зона без размеров
// отбрасывается, координаты обрезаются по карте позже (при использовании).
//
// Вход: text — JSON секции; out — куда сложить зоны.
// Выход: пустая строка при успехе; иначе текст ошибки с меткой секции.
std::string parseZones(const std::string& text, std::vector<Zone>& out) {
    json::Value root;
    std::string err;
    if (!json::parse(text, root, err)) return "ZONES: " + err;
    const json::Value* list = root.find("zones");
    if (!list) return {};
    for (const json::Value& item : list->items()) {
        Zone z;
        z.id = jsonFieldInt(item, "id", -1);
        z.name = jsonFieldStr(item, "name");
        z.x = jsonFieldInt(item, "x", 0);
        z.y = jsonFieldInt(item, "y", 0);
        z.w = jsonFieldInt(item, "w", 0);
        z.h = jsonFieldInt(item, "h", 0);
        z.side = jsonFieldInt(item, "side", -1);
        if (z.id < 0 || z.w <= 0 || z.h <= 0) continue;
        out.push_back(z);
    }
    return {};
}

// Разбирает секцию TRIGGERS (id 7).
//
// Формат:
//   {"version":1,"triggers":[{"id":1,"name":"...","when":"time","ticks":3000,
//                             "then":"win"}]}
//   when: time | zone_entered | units_in_zone
//   then: win | lose | message
//
// Вход: text — JSON секции; out — куда сложить триггеры.
// Выход: пустая строка при успехе; иначе текст ошибки с меткой секции.
std::string parseTriggers(const std::string& text, std::vector<Trigger>& out) {
    json::Value root;
    std::string err;
    if (!json::parse(text, root, err)) return "TRIGGERS: " + err;
    const json::Value* list = root.find("triggers");
    if (!list) return {};
    for (const json::Value& item : list->items()) {
        Trigger t;
        t.id = jsonFieldInt(item, "id", -1);
        t.name = jsonFieldStr(item, "name");
        t.zone = jsonFieldInt(item, "zone", -1);
        t.side = jsonFieldInt(item, "side", -1);
        t.count = jsonFieldInt(item, "count", 1);
        t.ticks = jsonFieldInt(item, "ticks", 0);
        t.text = jsonFieldStr(item, "text");

        const std::string when = jsonFieldStr(item, "when");
        if (when == "time") t.when = TriggerWhen::Time;
        else if (when == "zone_entered") t.when = TriggerWhen::ZoneEntered;
        else if (when == "units_in_zone") t.when = TriggerWhen::UnitsInZone;
        else if (!when.empty()) t.whenRaw = when;

        const std::string then = jsonFieldStr(item, "then");
        if (then == "win") t.then = TriggerThen::Win;
        else if (then == "lose") t.then = TriggerThen::Lose;
        else if (then == "message") t.then = TriggerThen::Message;
        else if (!then.empty()) t.thenRaw = then;

        // Неизвестные редактору условия/действия не выбрасываем: они
        // остаются в whenRaw/thenRaw и переживают сохранение.
        if (t.id < 0) continue;
        if (t.when == TriggerWhen::None && t.whenRaw.empty()) continue;
        out.push_back(t);
    }
    return {};
}

// Читает 16-битное число little-endian из двух байт.
//
// Вход: p — указатель на 2 доступных байта.
// Выход: значение 0..65535.
// Ошибки: не проверяет длину — вызывающий гарантирует, что байты есть.
std::uint16_t rd16(const std::uint8_t* p) {
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

// Читает 32-битное число little-endian из четырёх байт.
//
// Вход: p — указатель на 4 доступных байта.
// Выход: значение 0..2^32-1.
// Ошибки: не проверяет длину — вызывающий гарантирует.
std::uint32_t rd32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

// Идентификаторы секций. Совпадают с docs/FORMATS/map.md.
// Секции 7..9 (TRIGGERS, ZONES, OVERRIDES) зарезервированы и сейчас
// пропускаются как неизвестные.
constexpr std::uint8_t kSecTiles = 1;
constexpr std::uint8_t kSecUnits = 2;
constexpr std::uint8_t kSecMission = 3;
constexpr std::uint8_t kSecMusic = 4;
constexpr std::uint8_t kSecTileset = 5;
constexpr std::uint8_t kSecLevel = 6;
constexpr std::uint8_t kSecTriggers = 7;
constexpr std::uint8_t kSecZones = 8;
// Карты игры — единицы килобайт; лимит защищает от файла, который целиком
// читается в память и копируется в RawSection::data.
constexpr std::size_t kMaxMapFileBytes = 4u * 1024u * 1024u;

}  // namespace

// Читает карту .brmap в MapData. Подробное описание — в map.h.
//
// Порядок работы:
//   1. Файл читается целиком кусками по 4 КБ.
//   2. Проверяется заголовок и его поля.
//   3. Цикл по секциям: читаем id и size, проверяем границы, разбираем
//      известные id, неизвестные пропускаем.
//   4. После цикла проверяем, что TILES была.
tl::expected<MapData, LoadError> loadMap(const std::string& path) {
    MapData out;

    auto mapField = [](const std::string& msg) -> std::string {
        if (msg.find("версия") != std::string::npos) return "version";
        if (msg.find("TILES") != std::string::npos) return "TILES";
        if (msg.find("UNITS") != std::string::npos) return "UNITS";
        if (msg.find("секци") != std::string::npos) return "sections";
        if (msg.find("заголов") != std::string::npos ||
            msg.find("BRMP") != std::string::npos)
            return "header";
        if (msg.find("размер") != std::string::npos ||
            msg.find("карта") != std::string::npos)
            return "size";
        return {};
    };

    auto bad = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        std::string field = mapField(msg);
        return tl::unexpected(LoadError{LoadError::Code::InvalidData, path,
                                        std::move(field), std::move(msg)});
    };

    if (!fileExistsUtf8(path)) {
        return tl::unexpected(LoadError{LoadError::Code::NotFound, path,
                                        {}, "файл карты не найден"});
    }
    FILE* f = openFileUtf8(path, "rb");
    if (!f) {
        return tl::unexpected(LoadError{LoadError::Code::IoError, path,
                                        {}, "не открыть файл карты"});
    }

    // Файл небольшой (единицы килобайт), поэтому читаем целиком:
    // так проще проверять границы, чем при потоковом разборе.
    std::vector<std::uint8_t> buf;
    std::uint8_t chunk[4096];
    std::size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (buf.size() + n > kMaxMapFileBytes) {
            std::fclose(f);
            return bad("файл карты больше допустимого размера");
        }
        buf.insert(buf.end(), chunk, chunk + n);
    }
    std::fclose(f);

    auto badParse = [&](std::string msg) {
        const std::string prefix = path + ": ";
        if (msg.compare(0, prefix.size(), prefix) == 0)
            msg = msg.substr(prefix.size());
        std::string field = mapField(msg);
        return tl::unexpected(LoadError{LoadError::Code::ParseError,
                                        path, std::move(field),
                                        std::move(msg)});
    };

    if (buf.size() < 16) return badParse("файл короче заголовка");
    if (std::memcmp(buf.data(), "BRMP", 4) != 0) return badParse("не тот формат (нет BRMP)");

    out.version = rd16(&buf[4]);
    out.width = rd16(&buf[6]);
    out.height = rd16(&buf[8]);
    out.tileSize = buf[10];
    out.players = buf[11];
    const std::uint16_t sections = rd16(&buf[12]);

    // Версия 2 — записи юнитов по 5 байт, версия 3 — по 6 (1 байт на тайл),
    // версия 4 — 2 байта (uint16_t LE) на тайл.
    if (out.version != 2 && out.version != 3 && out.version != 4) {
        return tl::unexpected(LoadError{
            LoadError::Code::Unsupported, path, "version",
            "неподдерживаемая версия " + std::to_string(out.version)});
    }
    if (out.width < 8 || out.height < 8 || out.width > 256 || out.height > 256)
        return bad("недопустимый размер карты");
    // Ограничение и на произведение: 256*256 уже на пределе u16, но
    // проверяем явно, чтобы не полагаться на совпадение типов.
    if (out.width * out.height > 65536) return bad("карта слишком большая");

    std::size_t pos = 16;
    bool haveTiles = false;

    // Секции идут подряд. Каждая: 1 байт id, 4 байта длины, данные.
    for (std::uint16_t i = 0; i < sections; ++i) {
        if (pos + 5 > buf.size()) return badParse("секция обрезана");
        const std::uint8_t id = buf[pos];
        const std::uint32_t size = rd32(&buf[pos + 1]);
        pos += 5;
        if (pos + size > buf.size()) return badParse("данные секции обрезаны");

        const std::uint8_t* data = buf.data() + pos;

        // Копия секции для последующего сохранения без потерь.
        RawSection raw;
        raw.id = id;
        raw.data.assign(data, data + size);
        out.sections.push_back(std::move(raw));

        switch (id) {
            case kSecTiles:
                if (out.version >= 4) {
                    if (size != std::size_t(out.width) * out.height * 2)
                        return badParse("размер TILES не совпал");
                    out.tiles.resize(std::size_t(out.width) * out.height);
                    for (std::size_t k = 0; k < out.tiles.size(); ++k)
                        out.tiles[k] = rd16(data + k * 2);
                } else {
                    if (size != std::size_t(out.width) * out.height)
                        return badParse("размер TILES не совпал");
                    out.tiles.resize(size);
                    for (std::size_t k = 0; k < size; ++k)
                        out.tiles[k] = std::uint16_t(data[k]);
                }
                haveTiles = true;
                break;

            case kSecUnits: {
                if (size < 2) return badParse("секция UNITS короче 2 байт");
                const std::uint16_t count = rd16(data);
                const std::size_t rec = (out.version >= 3) ? 6 : 5;
                if (2 + std::size_t(count) * rec != size)
                    return badParse("UNITS: размер не совпал с count");
                out.units.resize(count);
                for (std::uint16_t k = 0; k < count; ++k) {
                    const std::uint8_t* r = data + 2 + k * rec;
                    UnitRecord u;
                    u.owner = r[0];
                    u.type = r[1];
                    u.x = r[2];
                    u.y = r[3];
                    u.level = r[4];
                    u.direction = (rec >= 6) ? (r[5] & 7) : 0;
                    // Координаты из файла не должны выходить за карту:
                    // иначе индекс сетки sy*width+sx выходит за границу
                    // вектора blocked.
                    if (u.x >= out.width || u.y >= out.height)
                        return badParse("UNITS: координата юнита вне карты");
                    out.units[k] = u;
                }
                break;
            }

            case kSecMission:
                out.missionJson.assign(reinterpret_cast<const char*>(data), size);
                break;
            case kSecMusic:
                out.musicJson.assign(reinterpret_cast<const char*>(data), size);
                break;
            case kSecTileset:
                out.tilesetJson.assign(reinterpret_cast<const char*>(data), size);
                break;
            case kSecLevel:
                out.levelJson.assign(reinterpret_cast<const char*>(data), size);
                break;

            default:
                // Неизвестная секция: пропускаем по длине. Именно это
                // позволяет добавлять новые секции, не ломая старый код.
                break;
        }
        pos += size;
    }

    if (!haveTiles) return badParse("нет обязательной секции TILES");

    // Секции триггеров и зон разбираем после чтения: JSON парсится
    // отдельным модулем, а сырые байты уже лежат в out.sections, поэтому
    // сохранение карты их не теряет.
    for (const RawSection& s : out.sections) {
        if (s.id == kSecZones) {
            const std::string e = parseZones(
                std::string(s.data.begin(), s.data.end()), out.zones);
            if (!e.empty()) return bad(path + ": " + e);
        } else if (s.id == kSecTriggers) {
            const std::string e = parseTriggers(
                std::string(s.data.begin(), s.data.end()), out.triggers);
            if (!e.empty()) return bad(path + ": " + e);
        }
    }
    return out;
}


// Достаёт строковое поле из JSON. Подробное описание — в map.h.
std::string jsonString(const std::string& json, const std::string& key) {
    json::Value root;
    std::string err;
    if (!json::parse(json, root, err)) return {};
    const json::Value* value = root.find(key);
    return value ? value->asString() : std::string();
}

namespace {

// Строка-поле секции по номеру; nullptr для неизвестного id.
std::string* sectionField(MapData& map, std::uint8_t id) {
    switch (id) {
        case 3: return &map.missionJson;
        case 4: return &map.musicJson;
        case 5: return &map.tilesetJson;
        case 6: return &map.levelJson;
        default: return nullptr;
    }
}

}  // namespace

bool setMapSection(MapData& map, std::uint8_t id, const std::string& text) {
    std::string* field = sectionField(map, id);
    if (!field) return false;
    *field = text;

    // Ищем такую же секцию в сыром списке и обновляем её.
    for (RawSection& s : map.sections) {
        if (s.id == id) {
            s.data.assign(text.begin(), text.end());
            return true;
        }
    }
    RawSection s;
    s.id = id;
    s.data.assign(text.begin(), text.end());
    map.sections.push_back(std::move(s));
    return true;
}

const std::string& mapSection(const MapData& map, std::uint8_t id) {
    static const std::string kEmpty;
    switch (id) {
        case 3: return map.missionJson;
        case 4: return map.musicJson;
        case 5: return map.tilesetJson;
        case 6: return map.levelJson;
        default: return kEmpty;
    }
}

// Переводит номер тайла карты в номер тайла изображения. Описание — в map.h.
std::vector<BuildingBlock> collectBuildings(const MapData& map,
                                            std::vector<char>* mask) {
    std::vector<BuildingBlock> blocks;
    if (mask) mask->assign(std::size_t(map.width) * map.height, 0);

    // Подземелье: tiles[0] — это map_type (1), а не тайл. Диапазон 79..112
    // в пещерах занят графикой стен, зданий там нет (проверено на всех
    // пяти подземельях: 808..1646 клеток иначе стали бы «зданиями»).
    if (map.tiles.empty() || map.tiles[0] == 1) return blocks;

    for (int y = 0; y < map.height; ++y) {
        for (int x = 0; x < map.width; ++x) {
            const int v = map.tile(std::uint16_t(x), std::uint16_t(y));
            if (v < 78 || v > 112) continue;

            BuildingBlock b;
            b.cx = x;
            b.cy = y;
            b.size = (v <= 107) ? 3 : 2;
            blocks.push_back(b);

            // Помечаем весь блок: центр и кайму.
            //
            // Осторожно с границами: у дома 3x3 центр в середине (dx,dy
            // от -1 до 1), а у 2x2 кайма лежит слева и сверху (120 —
            // запад, 121 — северо-запад, 122 — север), поэтому блок
            // занимает -1..0, а не -1..1.
            const int lo = -1;
            const int hi = (b.size == 3) ? 1 : 0;
            for (int dy = lo; dy <= hi; ++dy) {
                for (int dx = lo; dx <= hi; ++dx) {
                    const int nx = x + dx;
                    const int ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= map.width || ny >= map.height)
                        continue;
                    if (mask) (*mask)[std::size_t(ny) * map.width + nx] = 1;
                }
            }
        }
    }
    return blocks;
}

namespace {
// Направление от клетки каймы к центру (GSAT из оригинала).
constexpr int kCenterDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
constexpr int kCenterDy[8] = {0, 1, 1, 1, 0, -1, -1, -1};
}  // namespace

void placeBuildingTiles(MapData& map, int tile, int size, int cx, int cy) {
    auto put = [&](int x, int y, int v) {
        if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;
        map.tiles[std::size_t(y) * map.width + x] = std::uint16_t(v);
    };
    put(cx, cy, tile);
    if (size >= 3) {
        put(cx - 1, cy - 1, 121);
        put(cx, cy - 1, 122);
        put(cx + 1, cy - 1, 123);
        put(cx - 1, cy, 120);
        put(cx + 1, cy, 124);
        put(cx - 1, cy + 1, 127);
        put(cx, cy + 1, 126);
        put(cx + 1, cy + 1, 125);
    } else {
        // 2x2: центр в правом нижнем углу блока.
        put(cx - 1, cy - 1, 121);
        put(cx, cy - 1, 122);
        put(cx - 1, cy, 120);
    }
}

bool buildingCenterAt(const MapData& map, int x, int y, int* cx, int* cy) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return false;
    const int v = map.tile(std::uint16_t(x), std::uint16_t(y));

    // Сама клетка — центр здания.
    if (v >= 78 && v <= 112) {
        if (cx) *cx = x;
        if (cy) *cy = y;
        return true;
    }
    if (v < 120 || v > 127) return false;

    const int pos = v - 120;
    const int nx = x + kCenterDx[pos];
    const int ny = y + kCenterDy[pos];
    if (nx < 0 || ny < 0 || nx >= map.width || ny >= map.height) return false;
    const int c = map.tile(std::uint16_t(nx), std::uint16_t(ny));
    if (c < 78 || c > 112) return false;
    if (cx) *cx = nx;
    if (cy) *cy = ny;
    return true;
}

int resolveTile(const MapData& map, int x, int y) {
    // Направление от клетки каймы к центру здания (GSAT из оригинала):
    // запад, северо-запад, север, северо-восток, восток, юго-восток, юг,
    // юго-запад. Те же смещения, что и kCenterDx/kCenterDy выше.
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return 0;
    const int v = map.tile(std::uint16_t(x), std::uint16_t(y));

    // Одиночная клетка леса получает отдельный цельный спрайт,
    // иначе от трёхтайлового дерева остаётся обрезанный фрагмент.
    const bool hasSingleForest =
        map.tilesetJson.empty() ||
        map.tilesetJson.find("w1land") != std::string::npos ||
        map.tilesetJson.find("w2land") != std::string::npos ||
        map.tilesetJson.find("w4land") != std::string::npos;
    if (hasSingleForest && v >= 61 && v <= 63) {
        bool hasForestNeighbour = false;
        for (int dy = -1; dy <= 1 && !hasForestNeighbour; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = x + dx;
                const int ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= map.width ||
                    ny >= map.height)
                    continue;
                const int n = map.tile(std::uint16_t(nx),
                                       std::uint16_t(ny));
                if ((n >= 61 && n <= 63) || n == 384) {
                    hasForestNeighbour = true;
                    break;
                }
            }
        }
        if (!hasForestNeighbour) return 384;
    }

    // Обычный тайл — возвращаем как есть.
    if (v < 120 || v > 127) return v;

    const int pos = v - 120;
    const int nx = x + kCenterDx[pos];
    const int ny = y + kCenterDy[pos];
    if (nx < 0 || ny < 0 || nx >= map.width || ny >= map.height) return 1;

    const int c = map.tile(std::uint16_t(nx), std::uint16_t(ny));
    if (c >= 78 && c <= 107) return 128 + (c - 78) * 8 + pos;
    if (c >= 108 && c <= 112 && pos < 3) return 368 + (c - 108) * 3 + pos;
    // Осиротевшая кайма без центра здания не должна рисоваться служебным
    // тайлом: после перезаписи центра соседним зданием 120..127 — мусор.
    return 1;
}

// Достаёт целое поле из JSON. Подробное описание — в map.h.
int jsonInt(const std::string& json, const std::string& key, int fallback) {
    json::Value root;
    std::string err;
    if (!json::parse(json, root, err)) return fallback;
    const json::Value* value = root.find(key);
    return value ? value->asInt(fallback) : fallback;
}

namespace {

// Записывает 16-битное число little-endian.
void wr16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(std::uint8_t(v & 0xFF));
    out.push_back(std::uint8_t(v >> 8));
}

// Записывает 32-битное число little-endian.
void wr32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(std::uint8_t(v & 0xFF));
    out.push_back(std::uint8_t((v >> 8) & 0xFF));
    out.push_back(std::uint8_t((v >> 16) & 0xFF));
    out.push_back(std::uint8_t((v >> 24) & 0xFF));
}

}  // namespace

// Записывает карту в файл. Подробное описание — в map.h.
std::string saveMap(const MapData& map, const std::string& path) {
    if (map.width < 8 || map.height < 8 || map.width > 256 ||
        map.height > 256)
        return "недопустимый размер карты";
    if (map.tiles.size() != std::size_t(map.width) * map.height)
        return "размер TILES не совпал с размерами карты";
    if (map.units.size() > 0xFFFFu)
        return "слишком много юнитов для .brmap";

    std::vector<std::uint8_t> buf;
    buf.insert(buf.end(), {'B', 'R', 'M', 'P'});
    wr16(buf, 4);
    wr16(buf, map.width);
    wr16(buf, map.height);
    buf.push_back(map.tileSize ? map.tileSize : 16);
    buf.push_back(map.players ? map.players : 2);
    // Считаем, сколько секций реально будет записано: TILES, UNITS и все
    // прочие, кроме этих двух (они собираются из текущих данных).
    std::size_t extraSections = 0;
    for (const RawSection& s : map.sections)
        if (s.id != 1 && s.id != 2) ++extraSections;
    if (extraSections > 0xFFFFu - 2)
        return "слишком много секций для .brmap";
    wr16(buf, std::uint16_t(2 + extraSections));
    wr16(buf, 0);

    // Первой всегда идёт TILES с текущим содержимым.
    buf.push_back(1);
    wr32(buf, std::uint32_t(map.tiles.size() * 2));
    for (std::uint16_t t : map.tiles) wr16(buf, t);

    // Юниты пишутся заново из map.units — их тоже правит редактор.
    {
        std::vector<std::uint8_t> uni;
        uni.push_back(std::uint8_t(map.units.size() & 0xFF));
        uni.push_back(std::uint8_t((map.units.size() >> 8) & 0xFF));
        for (const UnitRecord& u : map.units) {
            uni.push_back(u.owner);
            uni.push_back(u.type);
            uni.push_back(u.x);
            uni.push_back(u.y);
            uni.push_back(u.level);
            uni.push_back(std::uint8_t(u.direction & 7));
        }
        buf.push_back(2);
        wr32(buf, std::uint32_t(uni.size()));
        buf.insert(buf.end(), uni.begin(), uni.end());
    }

    for (const RawSection& s : map.sections) {
        if (s.id == 1 || s.id == 2) continue;   // TILES и UNITS уже записаны
        buf.push_back(s.id);
        wr32(buf, std::uint32_t(s.data.size()));
        buf.insert(buf.end(), s.data.begin(), s.data.end());
    }
    if (buf.size() > kMaxMapFileBytes)
        return "файл карты больше допустимого размера";

    const std::string data(reinterpret_cast<const char*>(buf.data()),
                           buf.size());
    std::string writeErr;
    if (!writeFileAtomicallyUtf8(path, data, &writeErr))
        return "запись не удалась: " + path;
    return {};
}

}  // namespace br
