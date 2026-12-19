// editor/main — редактор карт breditor.
//
// Просмотр карты, свободная камера с зумом, палитра тайлов до 385,
// кисти местности/юнитов/зданий, отмена, сохранение .brmap v4.
// Спецификация по оригиналу — docs/EDITOR.md (разбор WMAPPER2.CPP).
//
// Управление:
//   левая кнопка мыши  — рисовать выбранным тайлом;
//   правая кнопка      — взять тайл из-под курсора (пипетка);
//   колесо мыши        — листать палитру;
//   стрелки или WASD   — прокрутка, +/− — зум;
//   Ctrl+S             — сохранить карту;
//   Ctrl+Shift+S       — сохранить карту как…;
//   Ctrl+O             — открыть другую карту…;
//   Ctrl+N             — новая карта;
//   Ctrl+Z             — отменить последнюю правку;
//   Esc                — выход.
//
// Зависимости: SDL3, brcore (map, terrain, sprites, units, tile_rects),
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
#include "core/rules.h"
#include "core/units.h"
#include "render/camera.h"
#include "render/atlas.h"
#include "render/font.h"
#include "render/scene.h"
#include "render/screenshot.h"
#include "render/units.h"
#include "editor/files.h"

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
    std::vector<std::uint16_t> undo;   // копия тайлов до первой правки
    std::string status;        // сообщение внизу панели

    int mode = 0;              // 0 — местность, 1 — юниты, 2 — здания
    int unitType = 0;          // выбранный тип юнита 0..kMaxUnitTypeId
    int buildType = 0;         // выбранное здание (индекс в kBuildings)
    int unitSide = 0;          // сторона: 0 игрок, 1 противник, 2 пленный
    std::vector<br::UnitRecord> undoUnits;   // снимок юнитов для отмены
};

Camera gCam;
int gZoomIdx = 2;    // индекс в kZoomSteps
Editor gEdit;
std::string gCurrentFile;    // путь текущей карты (пусто — новая)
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

// Ставит здание: центр и клетки каймы через общий помощник ядра.
void placeBuilding(br::MapData& map, int cx, int cy, const BuildingBrush& brush) {
    if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) return;
    if (gEdit.undo.empty()) gEdit.undo = map.tiles;

    br::placeBuildingTiles(map, brush.center, brush.size, cx, cy);
    gEdit.dirty = true;
}

// Убирает здание: весь блок заменяется травой.
void eraseBuilding(br::MapData& map, int cx, int cy, int size) {
    if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) return;
    if (gEdit.undo.empty()) gEdit.undo = map.tiles;

    const int lo = -1;
    const int hi = (size >= 3) ? 1 : 0;
    for (int dy = lo; dy <= hi; ++dy) {
        for (int dx = lo; dx <= hi; ++dx) {
            const int x = cx + dx;
            const int y = cy + dy;
            if (x < 0 || y < 0 || x >= map.width || y >= map.height) continue;
            map.tiles[std::size_t(y) * map.width + x] = 1;
        }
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

// Переключает набор тайлов (биом): перечитывает PNG-лист, таблицы
// координат, рамки зданий и пересобирает атлас.
bool applyTilesetSwitch(SDL_Renderer* ren, br::TileAtlas& atlas,
                        br::Content& content, const std::string& tilesetId) {
    if (tilesetId.size() < 2) return false;
    const std::string digit = tilesetId.substr(1, 1);
    const std::string png = "assets/sprites/tiles/w" + digit + "land.png";

    auto rectsR =
        br::loadTileRects("assets/data/tile_rects.json", tilesetId);
    if (!rectsR) {
        std::printf("набор: %s\n", rectsR.error().message.c_str());
        return false;
    }
    br::TileRects newRects = std::move(*rectsR);

    auto framesR =
        br::loadBuildingFrames("assets/data/building_frames.json", tilesetId);
    br::BuildingFrames newFrames;
    if (framesR) newFrames = std::move(*framesR);
    // В подземном наборе рамки могут отсутствовать; для редактора берём
    // базовую геометрию w1land, чтобы предпросмотр зданий не пропадал.
    if (framesR && newFrames.byTile.empty()) {
        if (auto base = br::loadBuildingFrames(
                "assets/data/building_frames.json", "w1land"))
            newFrames = std::move(*base);
    }

    atlas.destroy();
    if (!atlas.build(ren, png, newRects)) return false;

    content.tileRects = std::move(newRects);
    if (framesR) content.buildingFrames = std::move(newFrames);
    content.tilesetId = tilesetId;
    content.tilesetPath = png;
    std::printf("набор тайлов: %s (%s)\n", tilesetId.c_str(), png.c_str());
    return true;
}

// Геометрия палитры на экране.
void paletteRect(SDL_FRect& out) {
    out = SDL_FRect{float(kWidth - kPanel + 10), 150.0f,
                    float(kPalCols * kPalCell), float(kPalRows * kPalCell)};
}

// Переводит точку экрана в клетку карты.
void mouseToCell(float mx, float my, const br::MapData& map) {
    int cx = -1;
    int cy = -1;
    screenToCell(mx, my, gCam, map, cx, cy);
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
    const std::uint16_t v = std::uint16_t(gEdit.brush);
    if (map.tiles[i] == v) return;

    if (gEdit.undo.empty()) gEdit.undo = map.tiles;   // снимок для отмены
    map.tiles[i] = v;
    gEdit.dirty = true;
}

// Берёт тайл из-под курсора в кисть (пипетка).
void pickCell(const br::MapData& map, int x, int y) {
    if (x < 0 || y < 0 || x >= map.width || y >= map.height) return;
    gEdit.brush = int(map.tile(std::uint16_t(x), std::uint16_t(y)));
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
        gCurrentFile = path;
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
// Вход: ren, atlas, units, catalog, map, cam, waterPhase, ticks, files.
void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas,
               const br::BuildingFrames& frames, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const Camera& cam, int waterPhase, int ticks,
               const ed::FileOps& files) {
    SDL_SetRenderDrawColor(ren, 12, 12, 18, 255);
    SDL_RenderClear(ren);

    const int area = kWidth - kPanel;
    const float scale = float(cam.zoom) * float(br::kTileSide);
    const float offX = cam.worldToScreenX(0.0f, map) + cam.x;
    const float offY = cam.worldToScreenY(0.0f, map) + cam.y;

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
            const SDL_FRect dst{float(cx) * scale - cam.x + offX,
                                float(cy) * scale - cam.y + offY, scale, scale};
            const int t = underBuilding ? 1
                : br::terrainAnimatedTile(br::resolveTile(map, cx, cy), waterPhase);
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }

    if (cam.zoom >= 2) {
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
    static thread_local std::vector<Item> items;
    items.clear();
    items.reserve(blocks.size() + map.units.size());
    for (std::size_t i = 0; i < blocks.size(); ++i)
        items.push_back({float(blocks[i].cy + 1) * scale, 0, i});
    for (std::size_t i = 0; i < map.units.size(); ++i)
        items.push_back({float(map.units[i].y + 1) * scale, 1, i});
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        if (a.bottom != b.bottom) return a.bottom < b.bottom;
        return a.kind < b.kind;
    });

    const br::View view{cam.x, cam.y, cam.zoom, offX, offY};
    for (const Item& it : items) {
        if (it.kind == 0) {
            br::drawBuilding(ren, map, atlas, frames, blocks[it.index], view,
                             waterPhase);
            continue;
        }
        const auto& u = map.units[it.index];
        const float uh = scale * float(br::UnitAtlas::kCell) /
                         float(br::kTileSide);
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
    for (int side = 0; side < 4; ++side)
        if (SDL_Texture* t = units.texture(side))
            SDL_SetTextureColorMod(t, 255, 255, 255);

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
            const int maxTiles = std::max(385, atlas.count());
            if (t >= maxTiles) break;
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
        for (int side = 0; side < 4; ++side)
            if (SDL_Texture* t = units.texture(side))
                SDL_SetTextureColorMod(t, 255, 255, 255);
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

    // Файловые кнопки, имя файла, строка состояния и окно подтверждения.
    files.drawPanel(ren, gFont, gEdit.status);
    files.drawModal(ren, gFont);
}

}  // namespace

// Точка входа редактора.
//
// Аргументы:
//   --map <путь>   карта .brmap (по умолчанию w101_s4)
//   --shot <путь>  кадр в BMP и выход
//   --zoom <1|2|3|4|6|8>  начальный зум
//   --out <путь>   куда сохранять (по умолчанию — в тот же файл)
//   --new          новая пустая карта 64x64 вместо --map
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
    bool outExplicit = false;    // --out задан явно
    bool runSave = false;        // --save: сохранить после --paint и выйти
    bool newMap = false;         // --new: создать новую карту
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
        else if (a == "--out" && i + 1 < argc) {
            outPath = argv[++i];
            outExplicit = true;
        }
        else if (a == "--save") runSave = true;
        else if (a == "--new") newMap = true;
        else if (a == "--cycle-tileset") cycleTileset = true;
        else if (a == "--toggle-side") toggleSide = true;
        else if (a == "--paint" && i + 1 < argc) paintOps.push_back(argv[++i]);
        else if (a == "--unit" && i + 1 < argc) unitOps.push_back(argv[++i]);
        else if (a == "--building" && i + 1 < argc) buildOps.push_back(argv[++i]);
        else if (a == "--zoom" && i + 1 < argc) {
            // Принимаем множитель (1,2,3,4,6,8) и переводим в индекс шага.
            const int z = std::atoi(argv[++i]);
            gZoomIdx = 0;
            for (int k = 0; k < kZoomCount; ++k)
                if (abs(kZoomSteps[k] - z) < abs(kZoomSteps[gZoomIdx] - z))
                    gZoomIdx = k;
        }
    }
    gCam.zoom = zoomValue(gZoomIdx);
    gCam.viewW = float(kWidth - kPanel);
    gCam.viewH = float(kHeight);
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
        for (const br::LoadError& w : content.warnings)
            std::printf("внимание: %s\n",
                        br::formatError(w).c_str());
    }
    br::MapData& map = content.map;
    br::Rules& rules = content.rules;
    br::UnitCatalog& catalog = content.catalog;
    mapPath = content.mapPath;
    buildBrushList(content.rules);
    if (outPath == content.mapPath) outPath = mapPath;
    if (newMap) {
        content.map = ed::makeNewMap(content.map);
        content.mapPath.clear();
        mapPath.clear();
        if (!outExplicit) outPath.clear();
        gCurrentFile.clear();
        gEdit.dirty = true;
        std::printf("новая карта: %ux%u, юнитов %zu\n", map.width, map.height,
                    map.units.size());
    } else {
        gCurrentFile = mapPath;
    }
    const int tileCount = int(content.tileRects.byTile.size());

    std::printf("редактор: %s, %ux%u, юнитов %zu, тайлов %d\n", mapPath.c_str(),
                map.width, map.height, map.units.size(), tileCount);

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
    // Новый рендерер — новое поколение кэшей текстур (render/scene.h).
    br::noteRendererCreated();

    br::TileAtlas atlas;
    // Тайлы — только PNG-лист набора; старые .dat больше не читаются.
    if (!atlas.build(ren, content.tilesetPath, content.tileRects)) {
        std::printf("атлас: %s\n", SDL_GetError());
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    br::UnitAtlas unitAtlas;
    if (!unitAtlas.build(ren, catalog, "assets/sprites/units")) {
        std::printf("атлас юнитов: %s\n", SDL_GetError());
        gFont.destroy();
        atlas.destroy();
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    clampCamera(gCam, map);

    // Шрифт интерфейса и разбор секций свойств миссии.
    if (!gFont.load(ren, "assets/data/wfont.png"))
        std::printf("шрифт: не загружен assets/data/wfont.png\n");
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
                gEdit.brush = std::clamp(t, 0, 65535);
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
                    kTilesets[next].id, int(content.tileRects.byTile.size()));
    }
    if (toggleSide && gMetaOk) {
        const double h = getNumber(gMission, "human", 0);
        setNumber(gMission, "human", h > 0.5 ? 0 : 1);
        applySection(map, 3, gMission);
        std::printf("сторона игрока: %d -> %d\n", int(h), int(h > 0.5 ? 0 : 1));
    }

    if (runSave) {
        if (outPath.empty()) {
            std::printf("ошибка: для --new нужен --out <путь>\n");
            gFont.destroy();
            unitAtlas.destroy();
            atlas.destroy();
            SDL_DestroyRenderer(ren);
            SDL_DestroyWindow(win);
            SDL_Quit();
            return 1;
        }
        saveMapOrReport(map, outPath);
        // Без скриншота это разовый прогон: сохранили и вышли.
        if (shotPath.empty() && (paintOps.size() > 0 || unitOps.size() > 0 ||
                                 buildOps.size() > 0 ||
                                 cycleTileset || toggleSide || newMap)) {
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

    bool running = true;

    // Заново разбирает секции свойств миссии после загрузки/новой карты.
    auto reparseMeta = [&]() {
        std::string perr;
        gMetaOk = br::json::parse(map.missionJson, gMission, perr) &&
                  br::json::parse(map.musicJson, gMusic, perr) &&
                  br::json::parse(map.tilesetJson, gTileset, perr);
        if (!gMetaOk)
            std::printf("свойства миссии: %s\n", perr.c_str());
    };

    // Сбрасывает курсор, отмену, камеру и выбор кистей под новую карту.
    auto resetEditorState = [&]() {
        gEdit.undo.clear();
        gEdit.undoUnits.clear();
        gEdit.dirty = false;
        gEdit.paletteFirst = 0;
        gEdit.mode = 0;
        gEdit.buildType = 0;
        gEdit.unitType = 0;
        gCursorX = -1;
        gCursorY = -1;
        gPendingTileset.clear();
        gZoomIdx = zoomToFit(map);
        gCam.zoom = zoomValue(gZoomIdx);
        gCam.x = 0.0f;
        gCam.y = 0.0f;
        clampCamera(gCam, map);
        const int maxTile = std::max(0, atlas.count() - 1);
        gEdit.brush = SDL_clamp(gEdit.brush, 0, maxTile);
    };

    // Связка файловых операций с состоянием редактора.
    ed::FileOpsHost host;
    host.ren = ren;
    host.window = win;
    host.content = &content;
    host.atlas = &atlas;
    host.mapPath = &mapPath;
    host.outPath = &outPath;
    host.currentFile = &gCurrentFile;
    host.status = &gEdit.status;
    host.dirty = &gEdit.dirty;
    host.running = &running;
    host.mods = &modsList;
    host.onMapReplaced = [&]() {
        buildBrushList(content.rules);
        reparseMeta();
        resetEditorState();
    };
    ed::FileOps files(host);

    if (!shotPath.empty()) {
        gCursorX = 12;
        gCursorY = 6;
        drawScene(ren, atlas, content.buildingFrames, unitAtlas, catalog, map,
                  gCam, 0, 0, files);
        const bool ok = br::saveScreenshot(ren, shotPath);
        gFont.destroy();
        unitAtlas.destroy();
        atlas.destroy();
        SDL_DestroyRenderer(ren);
        SDL_DestroyWindow(win);
        SDL_Quit();
        std::printf("кадр: %s\n", ok ? "сохранён" : "ошибка");
        return ok ? 0 : 2;
    }

    std::uint64_t frames = 0;
    bool painting = false;   // левая кнопка удерживается

    while (running) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            SDL_ConvertEventToRenderCoordinates(ren, &ev);
            switch (ev.type) {
                case SDL_EVENT_QUIT:
                    files.requestQuit();
                    break;

                case SDL_EVENT_KEY_DOWN: {
                    const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;
                    const bool shift = (ev.key.mod & SDL_KMOD_SHIFT) != 0;
                    if (files.handleKey(ev.key.key, ctrl, shift)) break;
                    if (ctrl && ev.key.key == SDLK_Z) {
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
                        gZoomIdx = zoomUp(gZoomIdx);
                        gCam.zoom = zoomValue(gZoomIdx);
                        clampCamera(gCam, map);
                    } else if (ev.key.key == SDLK_MINUS || ev.key.key == SDLK_KP_MINUS) {
                        gZoomIdx = zoomDown(gZoomIdx);
                        gCam.zoom = zoomValue(gZoomIdx);
                        clampCamera(gCam, map);
                    } else if (ev.key.key == SDLK_F) {
                        // Вписать карту в окно.
                        gZoomIdx = zoomToFit(map);
                        gCam.zoom = zoomValue(gZoomIdx);
                        gCam.x = 0.0f;
                        gCam.y = 0.0f;
                        clampCamera(gCam, map);
                        gEdit.status = "масштаб по окну";
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_MOTION: {
                    if (files.modalOpen() || ed::dialogPending())
                        break;
                    SDL_FRect pal;
                    paletteRect(pal);
                    gOverPalette = ev.motion.x >= pal.x &&
                                   ev.motion.x < pal.x + pal.w &&
                                   ev.motion.y >= pal.y &&
                                   ev.motion.y < pal.y + pal.h;
                    mouseToCell(ev.motion.x, ev.motion.y, map);
                    if (painting && !gOverPalette) {
                        if (gEdit.mode == 1) placeUnit(map, gCursorX, gCursorY);
                        else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                                 gEdit.buildType < buildingCount())
                            placeBuilding(map, gCursorX, gCursorY,
                                          gBuildings[std::size_t(gEdit.buildType)]);
                        else paintCell(map, gCursorX, gCursorY);
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_WHEEL: {
                    if (files.modalOpen() || ed::dialogPending())
                        break;
                    // В SDL3 у события колеса нет поля модификаторов —
                    // состояние Ctrl спрашиваем отдельно.
                    const bool ctrlDown = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
                    if (ctrlDown) {
                        // Ctrl+колесо — масштаб; точка под курсором остаётся
                        // на месте, чтобы не терять место правки.
                        gZoomIdx = ev.wheel.y > 0 ? zoomUp(gZoomIdx)
                                                  : zoomDown(gZoomIdx);
                        zoomCameraAt(gCam, map, ev.wheel.mouse_x,
                                     ev.wheel.mouse_y, zoomValue(gZoomIdx),
                                     1, 8);
                    } else {
                        const int delta = ev.wheel.y > 0 ? -kPalCols : kPalCols;
                        const int maxTiles = std::max(385, atlas.count());
                        gEdit.paletteFirst =
                            SDL_clamp(gEdit.paletteFirst + delta, 0,
                                      std::max(0, maxTiles - kPalCols * kPalRows));
                    }
                    break;
                }

                case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                    if (files.modalOpen()) {
                        const int hit = ed::FileOps::hitConfirmButton(
                            ev.button.x, ev.button.y);
                        if (hit >= 0) {
                            files.clickConfirmButton(hit);
                        }
                        break;
                    }
                    if (ed::dialogPending()) break;

                    // Файловые кнопки: открыть, сохранить как, новый.
                    const int hitFile = ed::FileOps::hitFileButton(
                        ev.button.x, ev.button.y);
                    if (hitFile >= 0) {
                        files.clickFileButton(hitFile);
                        break;
                    }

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
                            const int maxTiles = std::max(385, atlas.count());
                            if (t >= 0 && t < maxTiles) gEdit.brush = t;
                        }
                    } else if (ev.button.button == SDL_BUTTON_LEFT) {
                        painting = true;
                        mouseToCell(ev.button.x, ev.button.y, map);
                        if (gEdit.mode == 1) placeUnit(map, gCursorX, gCursorY);
                        else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                                 gEdit.buildType < buildingCount())
                            placeBuilding(map, gCursorX, gCursorY,
                                          gBuildings[std::size_t(gEdit.buildType)]);
                        else paintCell(map, gCursorX, gCursorY);
                    } else if (ev.button.button == SDL_BUTTON_RIGHT) {
                        mouseToCell(ev.button.x, ev.button.y, map);
                        if (gEdit.mode == 1) eraseUnit(map, gCursorX, gCursorY);
                        else if (gEdit.mode == 2 && gEdit.buildType >= 0 &&
                                 gEdit.buildType < buildingCount())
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

        // Результат системного диалога (приходит из callback).
        files.poll();

        if (!files.modalOpen() && !ed::dialogPending()) {
            const bool* keys = SDL_GetKeyboardState(nullptr);
            const float step = 6.0f * float(gCam.zoom);
            if (keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]) gCam.x -= step;
            if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) gCam.x += step;
            if (keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_W]) gCam.y -= step;
            if (keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_S]) gCam.y += step;
            clampCamera(gCam, map);
        }

        // Смена набора тайлов: перечитываем файл и пересобираем атлас.
        if (!gPendingTileset.empty()) {
            applyTilesetSwitch(ren, atlas, content, gPendingTileset);
            gPendingTileset.clear();
        }

        const int waterPhase = int(frames / 12) % br::kWaterPhases;
        drawScene(ren, atlas, content.buildingFrames, unitAtlas, catalog, map,
                  gCam, waterPhase, int(frames), files);
        SDL_RenderPresent(ren);
        ++frames;
        SDL_Delay(16);
    }

    gFont.destroy();
    unitAtlas.destroy();
    atlas.destroy();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
