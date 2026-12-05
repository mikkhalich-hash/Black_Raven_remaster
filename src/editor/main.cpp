// editor/main — редактор карт breditor.
//
// Этап M5: просмотр карты, камера и зум, палитра тайлов, кисть, сохранение.
// Спецификация по оригиналу — docs/EDITOR.md (разбор WMAPPER2.CPP).
//
// Управление:
//   левая кнопка мыши  — рисовать выбранным тайлом;
//   правая кнопка      — взять тайл из-под курсора (пипетка);
//   колесо мыши        — листать палитру;
//   стрелки или WASD   — прокрутка, +/− — зум;
//   Ctrl+S             — сохранить карту;
//   Ctrl+Z             — отменить последнюю правку;
//   Esc                — выход.
//
// Зависимости: SDL3, brcore (map, tileset, terrain, sprites, units),
// brrender (atlas, units).
// Ассеты ищутся относительно текущего каталога: запускать из папки port/.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif
#include <string>
#include <vector>

#include "data/game_content.h"
#include "core/json.h"
#include "core/content.h"
#include "core/map.h"
#include "core/sprites.h"
#include "core/terrain.h"
#include "core/tileset.h"
#include "core/rules.h"
#include "core/units.h"
#include "render/atlas.h"
#include "render/font.h"
#include "render/scene.h"
#include "render/units.h"

namespace {

constexpr int kWidth = 1280;
constexpr int kHeight = 720;
constexpr int kPanel = 260;      // ширина панели справа
constexpr int kPalCols = 8;      // тайлов в ряду палитры
constexpr int kPalRows = 8;      // рядов палитры на экране
constexpr int kPalCell = 30;     // размер ячейки палитры

// Шаги зума. Целые множители дают чёткие пиксели без сглаживания.
constexpr int kZoomSteps[] = {1, 2, 3, 4, 6, 8};
constexpr int kZoomCount = int(sizeof(kZoomSteps) / sizeof(kZoomSteps[0]));

// Состояние камеры.
struct Camera {
    float x = 0.0f;
    float y = 0.0f;
    int zoom = 2;      // индекс в kZoomSteps
};

// Возвращает значение зума по индексу.
int zoomValue(int index) {
    if (index < 0) index = 0;
    if (index >= kZoomCount) index = kZoomCount - 1;
    return kZoomSteps[index];
}

// Следующий шаг зума вверх; индекс не выходит за границы.
int zoomUp(int index) { return index + 1 < kZoomCount ? index + 1 : index; }

// Следующий шаг зума вниз.
int zoomDown(int index) { return index > 0 ? index - 1 : index; }

// Наибольший шаг зума, при котором карта целиком помещается в окно.
//
// Вход: map — карта.
// Выход: индекс в kZoomSteps; минимум 0 (зум 1), даже если карта больше окна.
int zoomToFit(const br::MapData& map) {
    const int area = kWidth - kPanel;
    int best = 0;
    for (int i = 0; i < kZoomCount; ++i) {
        const int z = kZoomSteps[i];
        if (map.width * 16 * z <= area && map.height * 16 * z <= kHeight) best = i;
    }
    return best;
}

// Состояние редактирования.
struct Editor {
    int brush = 1;             // выбранный тайл (по умолчанию трава)
    int paletteFirst = 0;      // первый показанный тайл палитры
    bool dirty = false;        // были ли правки
    std::vector<std::uint8_t> undo;   // копия тайлов до первой правки
    std::string status;        // сообщение внизу панели

    int mode = 0;              // 0 — местность, 1 — юниты, 2 — здания
    int unitType = 0;          // выбранный тип юнита 0..kMaxUnitTypeId
    int buildType = 0;         // выбранное здание (индекс в kBuildings)
    int unitSide = 0;          // сторона: 0 игрок, 1 противник, 2 пленный
    std::vector<br::UnitRecord> undoUnits;   // снимок юнитов для отмены
};

Camera gCam;
Editor gEdit;
int gCursorX = -1;   // клетка под курсором
int gCursorY = -1;
bool gOverPalette = false;   // курсор над палитрой

// Шрифт интерфейса и разобранные секции свойств миссии.
br::FontAtlas gFont;
br::json::Value gMission;    // секция MISSION
br::json::Value gMusic;      // секция MUSIC
br::json::Value gTileset;    // секция TILESET
bool gMetaOk = false;        // удалось ли разобрать секции

// Набор тайлов, который нужно подгрузить в следующем кадре.
std::string gPendingTileset;

// Доступные наборы тайлов: идентификатор и подпись.
struct TilesetInfo {
    const char* id;
    const char* name;
};
const TilesetInfo kTilesets[] = {
    {"w1land", "Лес"},
    {"w2land", "Равнины"},
    {"w3land", "Пустыня"},
    {"w4land", "Зима"},
};
constexpr int kTilesetCount = int(sizeof(kTilesets) / sizeof(kTilesets[0]));

// Здания для кисти.
//
// Таблица берётся из данных (buildings.json), а не из кода: у каждого
// здания есть номер тайла центра, размер и владелец. Так редактор и
// движок видят одно и то же.
struct BuildingBrush {
    int center;       // тайл центра
    int size;         // 3 или 2
    int owner;        // 0 — люди, 1 — кунги, 2 — нейтральный
    std::string name;
};

// Список для палитры: строится по правилам при запуске.
std::vector<BuildingBrush> gBuildings;

// Заполняет список зданий из правил.
//
// Вход: rules — загруженные правила.
// Побочные эффекты: заполняет gBuildings, сохраняя порядок из данных.
void buildBrushList(const br::Rules& rules) {
    gBuildings.clear();
    for (const br::BuildingInfo& b : rules.buildings) {
        if (b.tile <= 0) continue;   // здание без тайла на карте не поставить
        BuildingBrush brush;
        brush.center = b.tile;
        brush.size = b.size;
        brush.owner = b.owner;
        brush.name = b.name;
        gBuildings.push_back(brush);
    }
}

// Число зданий в палитре.
int buildingCount() { return int(gBuildings.size()); }

// Смещения до клеток каймы.
//
// Таблица GSAT из оригинала даёт направление от клетки каймы к центру:
// (1, 65, 64, 63, -1, -65, -64, -63). Значит сама кайма лежит в
// противоположной стороне, и обход начинается с запада против часовой:
//   120 — запад, 121 — северо-запад, 122 — север, 123 — северо-восток,
//   124 — восток, 125 — юго-восток, 126 — юг, 127 — юго-запад.
// Проверено по картам оригинала: у дома в (19,30) кайма лежит именно так.
const int kEdgeDx[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
const int kEdgeDy[8] = {0, -1, -1, -1, 0, 1, 1, 1};

// Ставит здание: центр и клетки каймы.
//
// Логика:
//   1. В центр пишется номер здания (например 86).
//   2. В соседние клетки пишется 120 + номер стороны: так игра понимает,
//      какой стороной здание повёрнуто к клетке (развёртка GSADR).
//
// Вход: map — карта; cx, cy — клетка центра; brush — выбранное здание.
// Побочные эффекты: меняет map.tiles, помечает карту изменённой.
void placeBuilding(br::MapData& map, int cx, int cy, const BuildingBrush& brush) {
    if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) return;
    if (gEdit.undo.empty()) gEdit.undo = map.tiles;

    map.tiles[std::size_t(cy) * map.width + cx] = std::uint8_t(brush.center & 0x7F);

    // У 3x3 сторон восемь, у 2x2 — три (восток, юго-восток, юг).
    const int edges = (brush.size == 2) ? 3 : 8;
    for (int i = 0; i < edges; ++i) {
        const int x = cx + kEdgeDx[i];
        const int y = cy + kEdgeDy[i];
        if (x < 0 || y < 0 || x >= map.width || y >= map.height) continue;
        map.tiles[std::size_t(y) * map.width + x] = std::uint8_t(120 + i);
    }
    gEdit.dirty = true;
}

// Убирает здание: центр и кайма заменяются травой.
//
// Вход: map — карта; cx, cy — клетка центра; size — размер здания.
// Побочные эффекты: меняет map.tiles.
void eraseBuilding(br::MapData& map, int cx, int cy, int size) {
    if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) return;
    if (gEdit.undo.empty()) gEdit.undo = map.tiles;

    map.tiles[std::size_t(cy) * map.width + cx] = 1;   // трава
    const int edges = (size == 2) ? 3 : 8;
    for (int i = 0; i < edges; ++i) {
        const int x = cx + kEdgeDx[i];
        const int y = cy + kEdgeDy[i];
        if (x < 0 || y < 0 || x >= map.width || y >= map.height) continue;
        const std::uint8_t v = map.tiles[std::size_t(y) * map.width + x] & 0x7F;
        if (v >= 120 && v <= 127) map.tiles[std::size_t(y) * map.width + x] = 1;
    }
    gEdit.dirty = true;
}

// Прямоугольники строк свойств на панели.
//
// Вход: out — массив из четырёх прямоугольников (набор, сторона, музыка, режим).
// Выход: нет.
void propertyRects(SDL_FRect out[4]) {
    const float x = float(kWidth - kPanel + 10);
    const float w = float(kPanel - 20);
    for (int i = 0; i < 4; ++i) {
        out[i] = SDL_FRect{x, 404.0f + i * 26.0f, w, 22.0f};
    }
}

// Записывает изменённую секцию обратно в карту.
//
// Вход: map — карта; id — номер секции; value — новое значение.
// Побочные эффекты: обновляет JSON-строку и сырую секцию в карте.
void applySection(br::MapData& map, std::uint8_t id, const br::json::Value& value) {
    br::setMapSection(map, id, br::json::dump(value));
    gEdit.dirty = true;
}

// Меняет строковое поле значения.
void setField(br::json::Value& obj, const char* key, const std::string& text) {
    if (!obj.isObject()) return;
    for (auto& kv : obj.obj) {
        if (kv.first == key) {
            kv.second.type = br::json::Value::Type::String;
            kv.second.str = text;
            return;
        }
    }
    br::json::Value v;
    v.type = br::json::Value::Type::String;
    v.str = text;
    obj.obj.emplace_back(key, std::move(v));
}

// Меняет числовое поле значения.
void setNumber(br::json::Value& obj, const char* key, double num) {
    if (!obj.isObject()) return;
    for (auto& kv : obj.obj) {
        if (kv.first == key) {
            kv.second.type = br::json::Value::Type::Number;
            kv.second.num = num;
            return;
        }
    }
    br::json::Value v;
    v.type = br::json::Value::Type::Number;
    v.num = num;
    obj.obj.emplace_back(key, std::move(v));
}

// Читает число из поля; при отсутствии — значение по умолчанию.
double getNumber(const br::json::Value& obj, const char* key, double fallback) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asNumber(fallback) : fallback;
}

// Читает строку из поля.
std::string getString(const br::json::Value& obj, const char* key) {
    const br::json::Value* v = obj.find(key);
    return v ? v->asString() : std::string();
}

// Переключает набор тайлов (биом): перечитывает .dat, таблицы координат,
// цветные рамки зданий и пересобирает атлас.
bool applyTilesetSwitch(SDL_Renderer* ren, br::TileAtlas& atlas,
                        br::Content& content, const std::string& tilesetId) {
    if (tilesetId.size() < 2) return false;
    const std::string digit = tilesetId.substr(1, 1);
    const std::string path = "assets/data/w" + digit + "spr.dat";
    const std::string colorPng = "assets/sprites/tiles/w" + digit + "land.png";

    br::Tileset newTiles;
    const std::string terr = br::loadTileset(path, newTiles);
    if (!terr.empty()) {
        std::printf("набор: %s\n", terr.c_str());
        return false;
    }

    br::TileRects newRects;
    const std::string rErr = br::loadTileRects(
        "assets/data/tile_rects.json", tilesetId, newRects);
    br::BuildingFrames newFrames;
    const std::string fErr = br::loadBuildingFrames(
        "assets/data/building_frames.json", tilesetId, newFrames);
    // В подземном наборе рамки могут отсутствовать; для редактора берём
    // базовую геометрию w1land, чтобы предпросмотр зданий не пропадал.
    if (fErr.empty() && newFrames.byTile.empty()) {
        br::loadBuildingFrames("assets/data/building_frames.json", "w1land",
                               newFrames);
    }

    atlas.destroy();
    const bool ok = (rErr.empty() && atlas.buildColor(ren, colorPng, newRects)) ||
                    atlas.build(ren, newTiles, content.terrain, true);
    if (!ok) return false;

    content.tiles = std::move(newTiles);
    if (rErr.empty()) content.tileRects = std::move(newRects);
    if (fErr.empty()) content.buildingFrames = std::move(newFrames);
    content.tilesetId = tilesetId;
    content.tilesetPath = path;
    std::printf("набор тайлов: %s (%s)\n", tilesetId.c_str(), path.c_str());
    return true;
}

// Ограничивает камеру пределами карты.
void clampCamera(Camera& cam, const br::MapData& map) {
    const int area = kWidth - kPanel;
    const float worldW = float(map.width) * br::Tileset::kTileSide * zoomValue(cam.zoom);
    const float worldH = float(map.height) * br::Tileset::kTileSide * zoomValue(cam.zoom);
    if (worldW <= area) cam.x = 0.0f;
    else cam.x = SDL_clamp(cam.x, 0.0f, worldW - area);
    if (worldH <= kHeight) cam.y = 0.0f;
    else cam.y = SDL_clamp(cam.y, 0.0f, worldH - kHeight);
}

// Геометрия палитры на экране.
void paletteRect(SDL_FRect& out) {
    out = SDL_FRect{float(kWidth - kPanel + 10), 150.0f,
                    float(kPalCols * kPalCell), float(kPalRows * kPalCell)};
}

// Переводит точку экрана в клетку карты.
void mouseToCell(float mx, float my, const br::MapData& map) {
    const int area = kWidth - kPanel;
    const float scale = float(zoomValue(gCam.zoom)) * float(br::Tileset::kTileSide);
    const float worldW = float(map.width) * scale;
    const float worldH = float(map.height) * scale;
    const float offX = worldW < area ? (area - worldW) / 2.0f : 0.0f;
    const float offY = worldH < kHeight ? (kHeight - worldH) / 2.0f : 0.0f;

    const int cx = int((mx - offX + gCam.x) / scale);
    const int cy = int((my - offY + gCam.y) / scale);
    gCursorX = (cx >= 0 && cx < map.width) ? cx : -1;
    gCursorY = (cy >= 0 && cy < map.height) ? cy : -1;
}

// Красит клетку выбранным тайлом, запоминая состояние для отмены.
//
// Логика:
//   1. При первой правке копируются тайлы целиком — это и есть отмена.
//   2. Номер тайла пишется в карту; бит 7 не используется.
//
// Вход: map — карта; x, y — клетка.
// Побочные эффекты: меняет map.tiles и gEdit.undo.
void paintCell(br::MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;
    const std::size_t i = std::size_t(y) * map.width + x;
    const std::uint8_t v = std::uint8_t(gEdit.brush & 0x7F);
    if (map.tiles[i] == v) return;

    if (gEdit.undo.empty()) gEdit.undo = map.tiles;   // снимок для отмены
    map.tiles[i] = v;
    gEdit.dirty = true;
}

// Берёт тайл из-под курсора в кисть (пипетка).
void pickCell(const br::MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;
    gEdit.brush = map.tile(std::uint16_t(x), std::uint16_t(y)) & 0x7F;
}

// Ставит юнита в клетку.
//
// Логика:
//   1. Из клетки удаляется прежний юнит, если он там был.
//   2. Добавляется новый с выбранными типом, стороной и направлением 0.
//   3. При первой правке запоминается снимок списка — для отмены.
//
// Вход: map — карта; x, y — клетка.
// Побочные эффекты: меняет map.units и gEdit.undoUnits.
void placeUnit(br::MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;

    if (gEdit.undoUnits.empty()) gEdit.undoUnits = map.units;
    for (std::size_t i = 0; i < map.units.size(); ++i) {
        if (map.units[i].x == x && map.units[i].y == y) {
            map.units.erase(map.units.begin() + std::ptrdiff_t(i));
            break;
        }
    }
    br::UnitRecord u;
    u.owner = std::uint8_t(gEdit.unitSide);
    u.type = std::uint8_t(gEdit.unitType);
    u.x = std::uint8_t(x);
    u.y = std::uint8_t(y);
    u.level = 0;
    u.direction = 0;
    map.units.push_back(u);
    gEdit.dirty = true;
}

// Убирает юнита из клетки.
//
// Вход: map — карта; x, y — клетка.
// Побочные эффекты: меняет map.units и gEdit.undoUnits.
void eraseUnit(br::MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;
    for (std::size_t i = 0; i < map.units.size(); ++i) {
        if (map.units[i].x == x && map.units[i].y == y) {
            if (gEdit.undoUnits.empty()) gEdit.undoUnits = map.units;
            map.units.erase(map.units.begin() + std::ptrdiff_t(i));
            gEdit.dirty = true;
            return;
        }
    }
}

// Сохраняет карту в файл.
//
// Вход: map — карта; path — путь.
// Побочные эффекты: пишет файл, обновляет gEdit.status и gEdit.dirty.
void saveMapOrReport(const br::MapData& map, const std::string& path) {
    const std::string err = br::saveMap(map, path);
    if (err.empty()) {
        gEdit.dirty = false;
        gEdit.status = "сохранено: " + path;
        std::printf("сохранено: %s\n", path.c_str());
    } else {
        gEdit.status = "ошибка: " + err;
        std::printf("ошибка сохранения: %s\n", err.c_str());
    }
}

// Рисует кадр редактора.
//
// Логика:
//   1. Тайлы карты (с развёрткой каймы и анимацией воды).
//   2. Сетка при зуме ≥ 2, подсветка клетки под курсором, юниты.
//   3. Панель: выбранный тайл, палитра, подсказка, состояние.
//
// Вход: ren, atlas, units, catalog, map, cam, waterPhase, ticks.
void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas,
               const br::BuildingFrames& frames, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const Camera& cam, int waterPhase, int ticks) {
    SDL_SetRenderDrawColor(ren, 12, 12, 18, 255);
    SDL_RenderClear(ren);

    const int area = kWidth - kPanel;
    const float scale = float(zoomValue(cam.zoom)) * float(br::Tileset::kTileSide);
    const float worldW = float(map.width) * scale;
    const float worldH = float(map.height) * scale;
    const float offX = worldW < area ? (area - worldW) / 2.0f : 0.0f;
    const float offY = worldH < kHeight ? (kHeight - worldH) / 2.0f : 0.0f;

    // Видимая область в клетках.
    const int cx0 = int((cam.x) / scale);
    const int cy0 = int((cam.y) / scale);
    const int cx1 = SDL_min(int((cam.x + area) / scale) + 1, int(map.width));
    const int cy1 = SDL_min(int((cam.y + kHeight) / scale) + 1, int(map.height));

    // Слой 1: фон. Клетки зданий пропускаем — их рисует слой объектов.
    std::vector<char> buildingMask;
    const std::vector<br::BuildingBlock> blocks =
        br::collectBuildings(map, &buildingMask);

    for (int cy = SDL_max(0, cy0); cy < cy1; ++cy) {
        for (int cx = SDL_max(0, cx0); cx < cx1; ++cx) {
            const bool underBuilding =
                buildingMask[std::size_t(cy) * map.width + cx] != 0;
            if (underBuilding && !atlas.fromPng()) continue;
            const SDL_FRect dst{float(cx) * scale - cam.x + offX,
                                float(cy) * scale - cam.y + offY, scale, scale};
            const int t = underBuilding ? 1
                : br::terrainAnimatedTile(br::resolveTile(map, cx, cy), waterPhase);
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }

    if (zoomValue(cam.zoom) >= 2) {
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 50);
        for (int cx = SDL_max(0, cx0); cx <= cx1; ++cx) {
            const float px = float(cx) * scale - cam.x + offX;
            SDL_RenderLine(ren, px, 0.0f, px, float(kHeight));
        }
        for (int cy = SDL_max(0, cy0); cy <= cy1; ++cy) {
            const float py = float(cy) * scale - cam.y + offY;
            SDL_RenderLine(ren, 0.0f, py, float(area), py);
        }
    }

    if (gCursorX >= 0 && gCursorY >= 0) {
        if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
            gEdit.buildType < buildingCount()) {
            const BuildingBrush& bb =
                gBuildings[std::size_t(gEdit.buildType)];
            const int bsize = bb.size;
            const float x0 = float(gCursorX - 1) * scale - cam.x + offX;
            const float y0 = float(gCursorY - 1) * scale - cam.y + offY;
            const SDL_FRect r{x0, y0, float(bsize) * scale,
                              float(bsize) * scale};
            SDL_SetRenderDrawColor(ren, 120, 255, 160, 230);
            SDL_RenderRect(ren, &r);
            const SDL_FRect center{float(gCursorX) * scale - cam.x + offX,
                                   float(gCursorY) * scale - cam.y + offY,
                                   scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 255, 0, 220);
            SDL_RenderRect(ren, &center);
        } else {
            const SDL_FRect r{float(gCursorX) * scale - cam.x + offX,
                              float(gCursorY) * scale - cam.y + offY,
                              scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 255, 0, 220);
            SDL_RenderRect(ren, &r);
        }
    }

    // Слой 2: здания и юниты вместе, снизу вверх по нижней границе.
    struct Item { float bottom; int kind; std::size_t index; };
    std::vector<Item> items;
    items.reserve(blocks.size() + map.units.size());
    for (std::size_t i = 0; i < blocks.size(); ++i)
        items.push_back({float(blocks[i].cy + 1) * scale, 0, i});
    for (std::size_t i = 0; i < map.units.size(); ++i)
        items.push_back({float(map.units[i].y + 1) * scale, 1, i});
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.bottom != b.bottom) return a.bottom < b.bottom;
        return a.kind < b.kind;
    });

    const br::View view{cam.x, cam.y, zoomValue(cam.zoom), offX, offY};
    for (const Item& it : items) {
        if (it.kind == 0) {
            br::drawBuilding(ren, map, atlas, frames, blocks[it.index], view,
                             waterPhase);
            continue;
        }
        const auto& u = map.units[it.index];
        const float uh = scale * float(br::UnitAtlas::kCell) /
                         float(br::Tileset::kTileSide);
        const float px = float(u.x) * scale - cam.x + offX;
        const float py = float(u.y) * scale - cam.y + offY;
        const br::SidePalette& pal = catalog.paletteOf(u.owner);
        const bool ext = units.isExternal(u.type);
        if (!ext) {
            const SDL_FRect paperRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, Uint8((pal.paper >> 16) & 0xFF),
                                   Uint8((pal.paper >> 8) & 0xFF),
                                   Uint8(pal.paper & 0xFF), 255);
            SDL_RenderFillRect(ren, &paperRect);
        }
        // Внешний спрайт рисуем как есть, встроенный — в цвете чернил.
        SDL_Texture* unitTex = units.texture(u.owner);
        if (ext) SDL_SetTextureColorMod(unitTex, 255, 255, 255);
        else SDL_SetTextureColorMod(unitTex, Uint8((pal.ink >> 16) & 0xFF),
                                    Uint8((pal.ink >> 8) & 0xFF),
                                    Uint8(pal.ink & 0xFF));

        const br::UnitSprite* desc = catalog.byId(u.type);
        const int frame = desc
            ? br::unitFrameIndex(*desc, 0, (ticks / desc->stepTicks) % desc->steps, false)
            : 0;
        const SDL_FRect dst{px - (uh - scale) / 2.0f, py + scale - uh, uh, uh};
        const SDL_FRect src = units.srcRect(u.type, frame);
        SDL_RenderTexture(ren, unitTex, &src, &dst);
    }
    SDL_SetTextureColorMod(units.texture(), 255, 255, 255);

    // Панель.
    const SDL_FRect panel{float(kWidth - kPanel), 0.0f, float(kPanel), float(kHeight)};
    SDL_SetRenderDrawColor(ren, 32, 34, 44, 255);
    SDL_RenderFillRect(ren, &panel);

    // Выбранный тайл крупно.
    {
        const SDL_FRect src = atlas.srcRect(gEdit.brush);
        const SDL_FRect dst{float(kWidth - kPanel + 20), 20.0f, 96.0f, 96.0f};
        SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        SDL_SetRenderDrawColor(ren, 200, 200, 200, 255);
        SDL_RenderRect(ren, &dst);
    }

    // Палитра: в режиме местности — тайлы, в режиме юнитов — типы юнитов.
    SDL_FRect pal;
    paletteRect(pal);
    SDL_SetRenderDrawColor(ren, 22, 24, 32, 255);
    SDL_RenderFillRect(ren, &pal);

    if (gEdit.mode == 0) {
        for (int i = 0; i < kPalCols * kPalRows; ++i) {
            const int t = gEdit.paletteFirst + i;
            if (t >= 384) break;
            const int col = i % kPalCols;
            const int row = i / kPalCols;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
            if (t == gEdit.brush) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
        }
    } else if (gEdit.mode == 2) {
        // Здания: показываем центральные тайлы.
        for (int b = 0; b < buildingCount(); ++b) {
            const int col = b % kPalCols;
            const int row = b / kPalCols;
            if (row >= kPalRows) break;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            const SDL_FRect src = atlas.srcRect(gBuildings[std::size_t(b)].center);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
            if (b == gEdit.buildType) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
        }
    } else {
        int slot = 0;
        for (const br::UnitSprite& us : catalog.units) {
            const int t = us.id;
            const int col = slot % kPalCols;
            const int row = slot / kPalCols;
            ++slot;
            if (row >= kPalRows) break;
            const SDL_FRect dst{pal.x + col * kPalCell + 1.0f,
                                pal.y + row * kPalCell + 1.0f,
                                kPalCell - 2.0f, kPalCell - 2.0f};
            const SDL_FRect src = units.srcRect(t, 0);
            SDL_Texture* palTex = units.texture(gEdit.unitSide);
            SDL_SetTextureColorMod(palTex, 255, 255, 255);
            SDL_RenderTexture(ren, palTex, &src, &dst);
            if (t == gEdit.unitType) {
                SDL_SetRenderDrawColor(ren, 255, 220, 0, 255);
                SDL_RenderRect(ren, &dst);
            }
        }
        SDL_SetTextureColorMod(units.texture(), 255, 255, 255);
    }

    // Свойства миссии.
    // Каждая строка — кнопка: клик меняет значение.
    if (gMetaOk && gFont.valid()) {
        SDL_FRect rows[4];
        propertyRects(rows);

        const std::string setName = getString(gTileset, "name");
        const double human = getNumber(gMission, "human", 0);
        const double musicIndex = getNumber(gMusic, "index", 0);
        const std::string musicMode = getString(gMusic, "mode");

        const std::string texts[4] = {
            "Набор: " + setName,
            std::string("Сторона: ") + (human > 0.5 ? "кунги" : "люди"),
            "Музыка: " + std::to_string(int(musicIndex)),
            std::string("Режим: ") + (musicMode == "auto" ? "авто" : "фикс"),
        };

        for (int i = 0; i < 4; ++i) {
            SDL_SetRenderDrawColor(ren, 44, 47, 60, 255);
            SDL_RenderFillRect(ren, &rows[i]);
            SDL_SetRenderDrawColor(ren, 90, 96, 120, 255);
            SDL_RenderRect(ren, &rows[i]);
            gFont.draw(ren, rows[i].x + 4.0f, rows[i].y + 3.0f, 2, texts[i],
                       SDL_Color{230, 232, 240, 255});
        }
    }

    if (gFont.valid()) {
        const float infoX = float(kWidth - kPanel + 10);
        float infoY = 516.0f;
        const char* modeTitle = (gEdit.mode == 0) ? "Режим: Местность"
                              : (gEdit.mode == 1) ? "Режим: Юниты"
                                                  : "Режим: Здания";
        gFont.draw(ren, infoX, infoY, 1, modeTitle,
                   SDL_Color{150, 210, 255, 255});
        infoY += 16.0f;
        if (gEdit.mode == 0) {
            gFont.draw(ren, infoX, infoY, 1,
                       "Тайл: " + std::to_string(gEdit.brush),
                       SDL_Color{230, 232, 240, 255});
        } else if (gEdit.mode == 1) {
            if (const br::UnitSprite* d = catalog.byId(gEdit.unitType)) {
                gFont.draw(ren, infoX, infoY, 1,
                           d->name + " (" + std::to_string(d->id) + ")",
                           SDL_Color{255, 230, 110, 255});
                infoY += 14.0f;
                gFont.draw(ren, infoX, infoY, 1,
                           "Скор: " + std::to_string(d->moveSpeed) +
                               "  Сторона: " +
                               std::to_string(gEdit.unitSide),
                           SDL_Color{210, 215, 230, 255});
            }
        } else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                   gEdit.buildType < buildingCount()) {
            const BuildingBrush& bb =
                gBuildings[std::size_t(gEdit.buildType)];
            gFont.draw(ren, infoX, infoY, 1,
                       bb.name + " (" + std::to_string(bb.size) + "x" +
                           std::to_string(bb.size) + ")",
                       SDL_Color{255, 230, 110, 255});
        }
    }

    // Маркер «грязно» — точка в правом верхнем углу панели.
    if (gEdit.dirty) {
        const SDL_FRect dot{float(kWidth - 24), 18.0f, 12.0f, 12.0f};
        SDL_SetRenderDrawColor(ren, 255, 160, 0, 255);
        SDL_RenderFillRect(ren, &dot);
    }
}

// Снимает кадр в BMP.
bool saveShot(SDL_Renderer* ren, const char* path) {
    SDL_Surface* surf = SDL_RenderReadPixels(ren, nullptr);
    if (!surf) return false;
    const bool ok = SDL_SaveBMP(surf, path);
    SDL_DestroySurface(surf);
    return ok;
}

}  // namespace

// Точка входа редактора.
//
// Аргументы:
//   --map <путь>   карта .brmap (по умолчанию w101_s4)
//   --shot <путь>  кадр в BMP и выход
//   --zoom <1..4>  начальный зум
//   --out <путь>   куда сохранять (по умолчанию — в тот же файл)
//
// Выход: 0 успех, 1 ошибка загрузки или SDL, 2 не удался скриншот.
int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);
#endif
    std::string mapPath = "assets/data/maps/w101_s4.brmap";
    std::string shotPath;
    std::string outPath;
    bool runSave = false;        // --save: сохранить после --paint и выйти
    bool cycleTileset = false;   // --cycle-tileset: сменить набор тайлов
    bool toggleSide = false;     // --toggle-side: сменить сторону игрока
    std::vector<std::string> paintOps;   // --paint X,Y,TILE
    std::vector<std::string> unitOps;    // --unit X,Y,TYPE,SIDE
    std::vector<std::string> buildOps;   // --building X,Y,INDEX
    std::vector<std::string> modsList;   // --mods a,b: активные моды
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--map" && i + 1 < argc) mapPath = argv[++i];
        else if (a == "--mods" && i + 1 < argc) {
            const std::string list = argv[++i];
            std::size_t pos = 0;
            while (pos <= list.size()) {
                const std::size_t comma = list.find(',', pos);
                const std::string id = list.substr(pos, comma - pos);
                if (!id.empty()) modsList.push_back(id);
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
        }
        else if (a == "--shot" && i + 1 < argc) shotPath = argv[++i];
        else if (a == "--out" && i + 1 < argc) outPath = argv[++i];
        else if (a == "--save") runSave = true;
        else if (a == "--cycle-tileset") cycleTileset = true;
        else if (a == "--toggle-side") toggleSide = true;
        else if (a == "--paint" && i + 1 < argc) paintOps.push_back(argv[++i]);
        else if (a == "--unit" && i + 1 < argc) unitOps.push_back(argv[++i]);
        else if (a == "--building" && i + 1 < argc) buildOps.push_back(argv[++i]);
        else if (a == "--zoom" && i + 1 < argc) {
            // Принимаем множитель (1,2,3,4,6,8) и переводим в индекс шага.
            const int z = std::atoi(argv[++i]);
            gCam.zoom = 0;
            for (int k = 0; k < kZoomCount; ++k)
                if (abs(kZoomSteps[k] - z) < abs(kZoomSteps[gCam.zoom] - z))
                    gCam.zoom = k;
        }
    }
    if (outPath.empty()) outPath = mapPath;

    // Содержание грузится одним вызовом — тем же, что в игре.
    br::Content content;
    {
        const std::string cErr =
            br::data::loadGameContent("assets/manifest.json", mapPath, content,
                                      modsList);
        if (!cErr.empty()) {
            std::printf("%s\n", cErr.c_str());
            return 1;
        }
        for (const std::string& w : content.warnings)
            std::printf("внимание: %s\n", w.c_str());
    }
    br::MapData& map = content.map;
    br::TerrainData& terrain = content.terrain;
    br::Rules& rules = content.rules;
    br::Tileset& tiles = content.tiles;
    br::UnitCatalog& catalog = content.catalog;
    br::UnitSheets& sheets = content.sheets;
    mapPath = content.mapPath;
    buildBrushList(content.rules);
    if (outPath == content.mapPath) outPath = mapPath;

    std::printf("редактор: %s, %ux%u, юнитов %zu, тайлов %d\n", mapPath.c_str(),
                map.width, map.height, map.units.size(), tiles.count);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* win = SDL_CreateWindow("Чёрный Ворон — breditor", kWidth, kHeight, 0);
    if (!win) {
        std::printf("окно: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_Renderer* ren = SDL_CreateRenderer(win, nullptr);
    if (!ren) {
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    br::TileAtlas atlas;
    // Сначала пробуем готовый цветной атлас набора; иначе — раскраска
    // по местности, чтобы по цвету было видно, где трава, а где камень.
    if (!(!content.tilesetColorPath.empty() &&
          atlas.buildColor(ren, content.tilesetColorPath, content.tileRects)) &&
        !atlas.build(ren, tiles, terrain, true)) {
        std::printf("атлас: %s\n", SDL_GetError());
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    br::UnitAtlas unitAtlas;
    if (!unitAtlas.build(ren, catalog, sheets, false, "assets/sprites/units")) {
        std::printf("атлас юнитов: %s\n", SDL_GetError());
        atlas.destroy();
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    clampCamera(gCam, map);

    // Шрифт интерфейса и разбор секций свойств миссии.
    if (!gFont.load(ren, "assets/data/wfont.fnt"))
        std::printf("шрифт: не загружен assets/data/wfont.fnt\n");
    {
        std::string perr;
        gMetaOk = br::json::parse(map.missionJson, gMission, perr) &&
                  br::json::parse(map.musicJson, gMusic, perr) &&
                  br::json::parse(map.tilesetJson, gTileset, perr);
        if (!gMetaOk) std::printf("свойства миссии: %s\n", perr.c_str());
    }

    // Автоматическая правка для проверки сохранения: --paint X,Y,TILE.
    if (!paintOps.empty()) {
        for (const std::string& op : paintOps) {
            int x = 0, y = 0, t = 0;
            if (std::sscanf(op.c_str(), "%d,%d,%d", &x, &y, &t) == 3) {
                gEdit.brush = t & 0x7F;
                paintCell(map, x, y);
            }
        }
        std::printf("правок применено: %zu\n", paintOps.size());
    }
    // Автоматическая расстановка юнитов: --unit X,Y,TYPE,SIDE.
    for (const std::string& op : unitOps) {
        int x = 0, y = 0, t = 0, side = 0;
        if (std::sscanf(op.c_str(), "%d,%d,%d,%d", &x, &y, &t, &side) == 4) {
            gEdit.unitType = t;
            gEdit.unitSide = side;
            placeUnit(map, x, y);
        }
    }
    if (!unitOps.empty()) {
        std::printf("юнитов поставлено: %zu\n", unitOps.size());
        gEdit.mode = 1;   // показать палитру юнитов на скриншоте
    }

    // Автоматическая постановка зданий: --building X,Y,INDEX.
    for (const std::string& op : buildOps) {
        int x = 0, y = 0, b = 0;
        if (std::sscanf(op.c_str(), "%d,%d,%d", &x, &y, &b) == 3 &&
            b >= 0 && b < buildingCount()) {
            placeBuilding(map, x, y, gBuildings[std::size_t(b)]);
            std::printf("здание: %s (тайл %d) в (%d,%d)\n", gBuildings[std::size_t(b)].name.c_str(),
                        gBuildings[std::size_t(b)].center, x, y);
        }
    }
    if (!buildOps.empty()) gEdit.mode = 2;

    // Смена свойств для автотестов: набор тайлов и сторона игрока.
    if (cycleTileset && gMetaOk) {
        const std::string cur = getString(gTileset, "id");
        int next = 0;
        for (int i = 0; i < kTilesetCount; ++i)
            if (cur == kTilesets[i].id) next = (i + 1) % kTilesetCount;
        setField(gTileset, "id", kTilesets[next].id);
        setField(gTileset, "name", kTilesets[next].name);
        setField(gTileset, "file", std::string("tilesets/") + kTilesets[next].id + ".png");
        applySection(map, 5, gTileset);
        if (!applyTilesetSwitch(ren, atlas, content, kTilesets[next].id)) {
            std::printf("ошибка: не удалось переключить биом на %s\n",
                        kTilesets[next].id);
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        std::printf("биом сменён: %s -> %s (тайлов: %d)\n", cur.c_str(),
                    kTilesets[next].id, tiles.count);
    }
    if (toggleSide && gMetaOk) {
        const double h = getNumber(gMission, "human", 0);
        setNumber(gMission, "human", h > 0.5 ? 0 : 1);
        applySection(map, 3, gMission);
        std::printf("сторона игрока: %d -> %d\n", int(h), int(h > 0.5 ? 0 : 1));
    }

    if (runSave) {
        saveMapOrReport(map, outPath);
        // Без скриншота это разовый прогон: сохранили и вышли.
        if (shotPath.empty() && (paintOps.size() > 0 || unitOps.size() > 0 ||
                                 buildOps.size() > 0 ||
                                 cycleTileset || toggleSide)) {
            std::printf("готово, файл записан\n");
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 0;
        }
    }

    if (!shotPath.empty()) {
        gCursorX = 12;
        gCursorY = 6;
        drawScene(ren, atlas, content.buildingFrames, unitAtlas, catalog, map, gCam, 0, 0);
        const bool ok = saveShot(ren, shotPath.c_str());
        gFont.destroy();
        unitAtlas.destroy();
        atlas.destroy();
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        std::printf("кадр: %s\n", ok ? "сохранён" : "ошибка");
        return ok ? 0 : 2;
    }

    bool running = true;
    std::uint64_t frames = 0;
    bool painting = false;   // левая кнопка удерживается

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            switch (ev.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    break;

                case SDL_EVENT_KEY_DOWN: {
                    const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;
                    if (ev.key.key == SDLK_ESCAPE) {
                        running = false;
                    } else if (ctrl && ev.key.key == SDLK_S) {
                        saveMapOrReport(map, outPath);
                    } else if (ctrl && ev.key.key == SDLK_Z) {
                        if (!gEdit.undo.empty() || !gEdit.undoUnits.empty()) {
                            if (!gEdit.undo.empty()) {
                                map.tiles = gEdit.undo;
                                gEdit.undo.clear();
                            }
                            if (!gEdit.undoUnits.empty()) {
                                map.units = gEdit.undoUnits;
                                gEdit.undoUnits.clear();
                            }
                            gEdit.dirty = true;
                            gEdit.status = "отменено";
                        }
                    } else if (ev.key.key == SDLK_TAB) {
                        gEdit.mode = (gEdit.mode + 1) % 3;
                        gEdit.status = gEdit.mode == 0 ? "режим местности"
                                     : gEdit.mode == 1 ? "режим юнитов"
                                                       : "режим зданий";
                    } else if (ev.key.key == SDLK_1) {
                        gEdit.unitSide = 0;
                    } else if (ev.key.key == SDLK_2) {
                        gEdit.unitSide = 1;
                    } else if (ev.key.key == SDLK_3) {
                        gEdit.unitSide = 2;
                    } else if (ev.key.key == SDLK_PLUS || ev.key.key == SDLK_EQUALS ||
                               ev.key.key == SDLK_KP_PLUS) {
                        gCam.zoom = zoomUp(gCam.zoom);
                        clampCamera(gCam, map);
                    } else if (ev.key.key == SDLK_MINUS || ev.key.key == SDLK_KP_MINUS) {
                        gCam.zoom = zoomDown(gCam.zoom);
                        clampCamera(gCam, map);
                    } else if (ev.key.key == SDLK_F) {
                        // Вписать карту в окно.
                        gCam.zoom = zoomToFit(map);
                        gCam.x = 0.0f;
                        gCam.y = 0.0f;
                        clampCamera(gCam, map);
                        gEdit.status = "масштаб по окну";
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_MOTION: {
                    SDL_FRect pal;
                    paletteRect(pal);
                    gOverPalette = ev.motion.x >= pal.x &&
                                   ev.motion.x < pal.x + pal.w &&
                                   ev.motion.y >= pal.y &&
                                   ev.motion.y < pal.y + pal.h;
                    mouseToCell(ev.motion.x, ev.motion.y, map);
                    if (painting && !gOverPalette) {
                        if (gEdit.mode == 1) placeUnit(map, gCursorX, gCursorY);
                        else if (gEdit.mode == 2)
                            placeBuilding(map, gCursorX, gCursorY,
                                          gBuildings[std::size_t(gEdit.buildType)]);
                        else paintCell(map, gCursorX, gCursorY);
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_WHEEL: {
                    // В SDL3 у события колеса нет поля модификаторов —
                    // состояние Ctrl спрашиваем отдельно.
                    const bool ctrlDown = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
                    if (ctrlDown) {
                        // Ctrl+колесо — масштаб; точка под курсором остаётся
                        // на месте, чтобы не терять место правки.
                        const int before = zoomValue(gCam.zoom);
                        const float scaleBefore =
                            float(before) * float(br::Tileset::kTileSide);
                        const float wx = (ev.wheel.mouse_x + gCam.x) / scaleBefore;
                        const float wy = (ev.wheel.mouse_y + gCam.y) / scaleBefore;

                        gCam.zoom = ev.wheel.y > 0 ? zoomUp(gCam.zoom)
                                                   : zoomDown(gCam.zoom);
                        const float scaleAfter =
                            float(zoomValue(gCam.zoom)) * float(br::Tileset::kTileSide);
                        gCam.x = wx * scaleAfter - ev.wheel.mouse_x;
                        gCam.y = wy * scaleAfter - ev.wheel.mouse_y;
                        clampCamera(gCam, map);
                    } else {
                        const int delta = ev.wheel.y > 0 ? -kPalCols : kPalCols;
                        gEdit.paletteFirst =
                            SDL_clamp(gEdit.paletteFirst + delta, 0,
                                      384 - kPalCols * kPalRows);
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                    SDL_FRect pal;
                    paletteRect(pal);

                    // Строки свойств миссии — раньше палитры, они ниже неё.
                    SDL_FRect rows[4];
                    propertyRects(rows);
                    int hitRow = -1;
                    for (int i = 0; i < 4; ++i) {
                        if (ev.button.x >= rows[i].x && ev.button.x < rows[i].x + rows[i].w &&
                            ev.button.y >= rows[i].y && ev.button.y < rows[i].y + rows[i].h) {
                            hitRow = i;
                        }
                    }
                    if (hitRow >= 0 && gMetaOk) {
                        // Набор тайлов: следующий по кругу, подгрузка в цикле.
                        if (hitRow == 0) {
                            const std::string cur = getString(gTileset, "id");
                            int next = 0;
                            for (int i = 0; i < kTilesetCount; ++i)
                                if (cur == kTilesets[i].id) next = (i + 1) % kTilesetCount;
                            setField(gTileset, "id", kTilesets[next].id);
                            setField(gTileset, "name", kTilesets[next].name);
                            setField(gTileset, "file",
                                     std::string("tilesets/") + kTilesets[next].id + ".png");
                            applySection(map, 5, gTileset);
                            gPendingTileset = kTilesets[next].id;
                            gEdit.status = "набор тайлов сменён";
                        } else if (hitRow == 1) {
                            const double h = getNumber(gMission, "human", 0);
                            setNumber(gMission, "human", h > 0.5 ? 0 : 1);
                            applySection(map, 3, gMission);
                        } else if (hitRow == 2) {
                            const double idx = getNumber(gMusic, "index", 0);
                            setNumber(gMusic, "index", std::fmod(idx + 1.0, 8.0));
                            applySection(map, 4, gMusic);
                        } else {
                            const std::string m = getString(gMusic, "mode");
                            setField(gMusic, "mode", m == "auto" ? "fixed" : "auto");
                            applySection(map, 4, gMusic);
                        }
                        break;
                    }

                    const bool inPal = ev.button.x >= pal.x && ev.button.x < pal.x + pal.w &&
                                       ev.button.y >= pal.y && ev.button.y < pal.y + pal.h;
                    gOverPalette = inPal;
                    if (inPal) {
                        const int col = int((ev.button.x - pal.x) / kPalCell);
                        const int row = int((ev.button.y - pal.y) / kPalCell);
                        if (gEdit.mode == 2) {
                            const int b = row * kPalCols + col;
                            if (b >= 0 && b < buildingCount()) {
                                gEdit.buildType = b;
                                std::printf("здание: %s (тайл %d, %dx%d)\n",
                                            gBuildings[std::size_t(b)].name.c_str(), gBuildings[std::size_t(b)].center,
                                            gBuildings[std::size_t(b)].size, gBuildings[std::size_t(b)].size);
                            }
                        } else if (gEdit.mode == 1) {
                            const int slot = row * kPalCols + col;
                            const int t = (slot >= 0 && std::size_t(slot) < catalog.units.size())
                                              ? catalog.units[std::size_t(slot)].id
                                              : -1;
                            if (t >= 0) {
                                gEdit.unitType = t;
                                // Подробные сведения о типе — в консоль.
                                if (const br::UnitSprite* d = catalog.byId(t)) {
                                    std::printf("%s: кадров %d, шаг %d тиков (%.1f fps), "
                                                "скорость %d (диаг. %d), %d тактов/пиксель\n",
                                                d->name.c_str(), d->frames, d->stepTicks,
                                                d->animFps, d->moveSpeed, d->moveDiag,
                                                d->moveTicksPerPixel);
                                }
                                if (const br::UnitStats* st = rules.unit(t)) {
                                    std::printf("  здоровье %d, мана %d, удар %d, "
                                                "защита %d, видимость %d, скан %d\n",
                                                st->health, st->mana, st->attack,
                                                st->defense, st->sight, st->scan);
                                }
                            }
                        } else {
                            const int t = gEdit.paletteFirst + row * kPalCols + col;
                            if (t >= 0 && t < 384) gEdit.brush = t;
                        }
                    } else if (ev.button.button == SDL_BUTTON_LEFT) {
                        painting = true;
                        mouseToCell(ev.button.x, ev.button.y, map);
                        if (gEdit.mode == 1) placeUnit(map, gCursorX, gCursorY);
                        else if (gEdit.mode == 2)
                            placeBuilding(map, gCursorX, gCursorY,
                                          gBuildings[std::size_t(gEdit.buildType)]);
                        else paintCell(map, gCursorX, gCursorY);
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        mouseToCell(ev.button.x, ev.button.y, map);
                        if (gEdit.mode == 1) eraseUnit(map, gCursorX, gCursorY);
                        else if (gEdit.mode == 2)
                            eraseBuilding(map, gCursorX, gCursorY,
                                          gBuildings[std::size_t(gEdit.buildType)].size);
                        else pickCell(map, gCursorX, gCursorY);
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_BUTTON_UP:
                    if (ev.button.button == SDL_BUTTON_LEFT) painting = false;
                    break;

                default:
                    break;
            }
        }

        const bool* keys = SDL_GetKeyboardState(nullptr);
        const float step = 6.0f * float(zoomValue(gCam.zoom));
        if (keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]) gCam.x -= step;
        if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) gCam.x += step;
        if (keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_W]) gCam.y -= step;
        if (keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_S]) gCam.y += step;
        clampCamera(gCam, map);

        // Смена набора тайлов: перечитываем файл и пересобираем атлас.
        if (!gPendingTileset.empty()) {
            applyTilesetSwitch(ren, atlas, content, gPendingTileset);
            gPendingTileset.clear();
        }

        const int waterPhase = int(frames / 12) % br::kWaterPhases;
        drawScene(ren, atlas, content.buildingFrames, unitAtlas, catalog, map, gCam, waterPhase, int(frames));
        SDL_RenderPresent(ren);
        ++frames;
        SDL_Delay(16);
    }

    if (gEdit.dirty) saveMapOrReport(map, outPath);

    gFont.destroy();
    unitAtlas.destroy();
    atlas.destroy();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
