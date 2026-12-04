// render/world_view — отрисовка мира: реализация.
//
// Подробное описание — в render/world_view.h.
//
// Зависимости: game/camera.h, core и render.
#include "render/world_view.h"

#include <algorithm>

#include "core/terrain.h"
#include "core/tileset.h"
#include "core/units.h"
#include "core/path.h"
#include "render/scene.h"

// Отладка: рамка клетки под каждым юнитом.
bool gDebugCells = false;

namespace {

// Элемент слоя объектов (здание или юнит) для сортировки снизу вверх.
struct Item {
    float bottom;    // нижняя граница в пикселях мира
    int kind;        // 0 — здание, 1 — юнит
    std::size_t index;
};

// Переиспользуемый буфер сортировки: drawScene вызывается каждый кадр,
// а items раньше выделялся заново на каждом кадре.
thread_local std::vector<Item> items;

}  // namespace

// Применяет построенные здания: пишет тайлы в карту и пересобирает блоки.
//
// Логика: симуляция только сообщает, что здание готово (newBuildings);
// карта и готовые блоки — достояние игры, поэтому обновление здесь.
//
// Вход: sim — состояние; content — данные (карта меняется).
// Ставит пни на месте срубленных деревьев. Описание — в world_view.h.
void applyFelledTrees(br::SimState& sim, br::Content& content) {
    if (sim.felledTrees.empty()) return;

    const int w = int(content.map.width);
    const int h = int(content.map.height);
    auto isTreeTile = [&](int x, int y) -> bool {
        if (x < 0 || y < 0 || x >= w || y >= h) return false;
        const int v = int(content.map.tiles[std::size_t(y) * w + x] & 0x7F);
        return v >= 61 && v <= 63;
    };

    // Верх/середина/низ леса определяются соседями по вертикали:
    // 63 — макушка (сверху нет леса), 62 — середина, 61 — низ (снизу нет леса).
    auto refreshTreeEdge = [&](int x, int y) {
        if (!isTreeTile(x, y)) return;
        const bool up = isTreeTile(x, y - 1);
        const bool down = isTreeTile(x, y + 1);
        std::uint8_t nextTile = 63;
        if (up && down) nextTile = 62;
        else if (up && !down) nextTile = 61;
        content.map.tiles[std::size_t(y) * w + x] = nextTile;
    };

    for (const br::FelledTree& t : sim.felledTrees) {
        if (t.x < 0 || t.y < 0 || t.x >= w || t.y >= h) continue;
        const std::size_t idx =
            std::size_t(t.y) * std::size_t(w) + std::size_t(t.x);
        content.map.tiles[idx] = 6;   // пень
        if (!sim.grid.blocked.empty() && idx < sim.grid.blocked.size())
            sim.grid.blocked[idx] = 0;

        // В подземелье тайлы 61..63 — элементы стен/дверей, кромки леса не строим.
        if (!content.levelFile.underground()) {
            refreshTreeEdge(t.x, t.y - 1);
            refreshTreeEdge(t.x, t.y + 1);
        }
    }
    sim.felledTrees.clear();
}

void applyBuiltTiles(br::SimState& sim, br::Content& content) {
    if (sim.builtTiles.empty()) return;
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    for (const br::BuiltTile& t : sim.builtTiles) {
        if (t.x < 0 || t.y < 0 || t.x >= w || t.y >= h) continue;
        const std::size_t idx =
            std::size_t(t.y) * std::size_t(w) + std::size_t(t.x);
        content.map.tiles[idx] = std::uint8_t(t.tile & 0x7F);
        if (t.block && !sim.grid.blocked.empty() &&
            idx < sim.grid.blocked.size())
            sim.grid.blocked[idx] = 1;
    }
    sim.builtTiles.clear();
}

void applyRazedWalls(br::SimState& sim, br::Content& content) {
    if (sim.razedWalls.empty()) return;
    const int w = int(content.map.width);
    const int h = int(content.map.height);
    for (const br::RazedWall& rw : sim.razedWalls) {
        if (rw.x < 0 || rw.y < 0 || rw.x >= w || rw.y >= h) continue;
        const std::size_t idx =
            std::size_t(rw.y) * std::size_t(w) + std::size_t(rw.x);
        if ((content.map.tiles[idx] & 0x7F) == 66)
            content.map.tiles[idx] = 1;
        if (!sim.grid.blocked.empty() && idx < sim.grid.blocked.size())
            sim.grid.blocked[idx] = 0;
    }
    sim.razedWalls.clear();
}

void applyNewBuildings(br::SimState& sim, br::Content& content) {
    if (sim.newBuildings.empty()) return;
    for (const br::NewBuilding& nb : sim.newBuildings) {
        const br::BuildingInfo* bi = content.rules.building(nb.type);
        if (!bi) continue;
        int tile = bi->tile;
        // Стадии стройки: у 3x3 тайлы 80..85 (люди) и 94..99 (кунги),
        // у 2x2 — 109 (изба) и 111 (шатёр). -1 — здание готово.
        if (nb.stage >= 0) {
            if (nb.size >= 3)
                tile = (nb.owner == 1 ? 94 : 80) + (nb.stage % 6);
            else
                tile = (bi->tile == 112) ? 111 : 109;
        }
        br::placeBuildingTiles(content.map, tile, nb.size, nb.cx, nb.cy);
    }
    content.buildings = br::collectBuildings(content.map, &content.buildingMask);
    sim.newBuildings.clear();
}

void applyDestroyedBuildings(br::SimState& sim, br::Content& content) {
    if (sim.razedBuildings.empty()) return;
    // Оригинальный DESTRY: 17 — центр, 18..25 — кольцо по часовой
    // (WLIH.A80: 17, влево, вверх, вправо, вправо, вниз, вниз, влево, влево).
    static const std::uint8_t ruins3[3][3] = {
        {19, 20, 21},
        {18, 17, 22},
        {25, 24, 23},
    };
    for (const br::BuildingState& b : sim.razedBuildings) {
        if (b.size >= 3) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = b.cx + dx;
                    const int y = b.cy + dy;
                    if (x < 0 || y < 0 || x >= content.map.width ||
                        y >= content.map.height)
                        continue;
                    content.map.tiles[std::size_t(y) * content.map.width +
                                      std::size_t(x)] =
                        ruins3[dy + 1][dx + 1];
                }
            }
        } else {
            // 2×2: правый нижний угол — 23, левый нижний — 25,
            // левый верхний — 19, правый верхний — 21.
            static const std::uint8_t ruins2[2][2] = {
                {19, 21},
                {25, 23},
            };
            for (int dy = 0; dy < 2; ++dy) {
                for (int dx = 0; dx < 2; ++dx) {
                    const int x = b.cx - 1 + dx;
                    const int y = b.cy - 1 + dy;
                    if (x < 0 || y < 0 || x >= content.map.width ||
                        y >= content.map.height)
                        continue;
                    content.map.tiles[std::size_t(y) * content.map.width +
                                      std::size_t(x)] = ruins2[dy][dx];
                }
            }
        }
    }
    sim.razedBuildings.clear();
    content.buildings =
        br::collectBuildings(content.map, &content.buildingMask);
    // Разрушенное здание/шахта больше не блокирует клетки.
    sim.grid = br::makePathGrid(content.map, content.terrain);
    // Пересборка по тайлам не должна разблокировать живые здания, чьи
    // клетки ещё не записаны в карту (например, только что построенные).
    for (const br::BuildingState& b : sim.buildings) {
        if (!b.alive) continue;
        const int lo = -1;
        const int hi = (b.size >= 3) ? 1 : 0;
        for (int dy = lo; dy <= hi; ++dy)
            for (int dx = lo; dx <= hi; ++dx) {
                const int gx = b.cx + dx;
                const int gy = b.cy + dy;
                if (gx >= 0 && gy >= 0 && gx < sim.grid.width &&
                    gy < sim.grid.height)
                    sim.grid.blocked[std::size_t(gy) *
                                         std::size_t(sim.grid.width) +
                                     std::size_t(gx)] = 1;
            }
    }
}


// Рисует рамку установки (отладка). Описание — в world_view.h.
void drawPlacementFrame(SDL_Renderer* ren, const Camera& cam,
                        const br::MapData& map, int cx, int cy, int size,
                        bool ok) {
    const float scale = float(cam.zoom) * float(br::Tileset::kTileSide);
    const float worldW = float(map.width) * scale;
    const float worldH = float(map.height) * scale;
    const float offX = worldW < kWidth ? (kWidth - worldW) / 2.0f : 0.0f;
    const float offY = worldH < kHeight ? (kHeight - worldH) / 2.0f : 0.0f;
    const int half = size >= 2 ? 1 : 0;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    for (int dy = -half; dy <= half; ++dy)
        for (int dx = -half; dx <= half; ++dx) {
            if (size == 2 && (dx > 0 || dy > 0)) continue;
            const int x = cx + dx;
            const int y = cy + dy;
            const SDL_FRect cell{float(x) * scale - cam.x + offX,
                                 float(y) * scale - cam.y + offY, scale, scale};
            if (ok) {
                SDL_SetRenderDrawColor(ren, 80, 220, 110, 110);
                SDL_RenderFillRect(ren, &cell);
                SDL_SetRenderDrawColor(ren, 150, 255, 170, 255);
            } else {
                SDL_SetRenderDrawColor(ren, 220, 70, 70, 110);
                SDL_RenderFillRect(ren, &cell);
                SDL_SetRenderDrawColor(ren, 255, 120, 120, 255);
            }
            // Рамка в 2 пикселя, чтобы её было видно на любом фоне.
            SDL_RenderRect(ren, &cell);
            const SDL_FRect inner{cell.x + 1.0f, cell.y + 1.0f, cell.w - 2.0f,
                                  cell.h - 2.0f};
            SDL_RenderRect(ren, &inner);
        }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

// Рисует предпросмотр стройки: полупрозрачные клетки будущего здания —
// бледно-зелёные, где строить можно, и бледно-красные, где нельзя, плюс
// рамку (сплошную или пунктирную).
//
// Вход: ren; preview — что и где строим; cam, map — для перевода клеток в
// экранные координаты (как в drawScene).
void drawBuildPreview(SDL_Renderer* ren, const BuildPreview& preview,
                      const Camera& cam, const br::MapData& map) {
    if (preview.type < 0) return;
    const float scale = float(cam.zoom) * float(br::Tileset::kTileSide);
    const float worldW = float(map.width) * scale;
    const float worldH = float(map.height) * scale;
    const float offX = worldW < kWidth ? (kWidth - worldW) / 2.0f : 0.0f;
    const float offY = worldH < kHeight ? (kHeight - worldH) / 2.0f : 0.0f;

    const int half = preview.size / 2;
    for (int dy = -half; dy <= half; ++dy)
        for (int dx = -half; dx <= half; ++dx) {
            // Блок 2x2 занимает клетки левее и выше центра.
            if (preview.size == 2 && (dx > 0 || dy > 0)) continue;
            const int cx = preview.cx + dx;
            const int cy = preview.cy + dy;
            if (cx < 0 || cy < 0 || cx >= map.width || cy >= map.height) continue;
            const float px = float(cx) * scale - cam.x + offX;
            const float py = float(cy) * scale - cam.y + offY;
            SDL_FRect cell{px, py, scale, scale};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            if (preview.ok)
                SDL_SetRenderDrawColor(ren, 80, 200, 90, 90);
            else
                SDL_SetRenderDrawColor(ren, 210, 70, 70, 90);
            SDL_RenderFillRect(ren, &cell);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }

    const float bx = float(preview.cx - 1) * scale - cam.x + offX;
    const float by = float(preview.cy - 1) * scale - cam.y + offY;
    const float bw = (preview.size == 2 ? 2.0f : 3.0f) * scale;
    const SDL_FRect box{bx, by, bw, bw};
    if (preview.ok) {
        SDL_SetRenderDrawColor(ren, 120, 255, 120, 255);
        SDL_RenderRect(ren, &box);
    } else {
        SDL_SetRenderDrawColor(ren, 255, 120, 120, 255);
        for (float x = bx; x < bx + bw; x += 8.0f) {
            const SDL_FRect top{x, by, 4.0f, 1.0f};
            const SDL_FRect bot{x, by + bw - 1.0f, 4.0f, 1.0f};
            SDL_RenderFillRect(ren, &top);
            SDL_RenderFillRect(ren, &bot);
        }
        for (float y = by; y < by + bw; y += 8.0f) {
            const SDL_FRect left{bx, y, 1.0f, 4.0f};
            const SDL_FRect right{bx + bw - 1.0f, y, 1.0f, 4.0f};
            SDL_RenderFillRect(ren, &left);
            SDL_RenderFillRect(ren, &right);
        }
    }
}

void drawScene(SDL_Renderer* ren, br::TileAtlas& atlas, br::UnitAtlas& units,
               const br::UnitCatalog& catalog, const br::MapData& map,
               const br::SimState& sim, const std::vector<int>& selection,
               const Camera& cam,
               int waterPhase, int ticks, const br::Rules& rules,
               br::CorpseAtlas* corpseAtlas, const br::CorpseTable& corpseTable,
               const br::FogState* fog, bool fogEnabled,
               const std::vector<br::BuildingBlock>& blocks,
               const std::vector<char>& buildingMask,
               const br::BuildingFrames& buildingFrames,
               br::FontAtlas* hudFont, br::EffectAtlas* effectAtlas,
               const br::EffectsData* effects,
               const std::vector<int>* unitGroups) {
    SDL_SetRenderDrawColor(ren, 12, 12, 18, 255);
    SDL_RenderClear(ren);

    const int tilePx = br::Tileset::kTileSide;
    const float scale = float(cam.zoom) * float(tilePx);

    // Если карта меньше окна — центрируем её; иначе прижимаем к левому краю.
    const float worldW = float(map.width) * scale;
    const float worldH = float(map.height) * scale;
    const float offX = worldW < kWidth ? (kWidth - worldW) / 2.0f : 0.0f;
    const float offY = worldH < kHeight ? (kHeight - worldH) / 2.0f : 0.0f;

    // Слой 1: фон. Клетки, занятые зданиями, пропускаем — их рисует слой
    // объектов. Маска и блоки приходят готовыми из content (собраны один
    // раз при загрузке), поэтому на каждый кадр карту не сканируем.

    for (std::uint16_t cy = 0; cy < map.height; ++cy) {
        const float dy = float(cy) * scale - cam.y + offY;
        if (dy > kHeight || dy + scale < 0) continue;
        for (std::uint16_t cx = 0; cx < map.width; ++cx) {
            const bool underBuilding =
                buildingMask[std::size_t(cy) * map.width + cx] != 0;
            // В цветном атласе у зданий прозрачный фон: под ними нужна
            // земля, иначе сквозь окна будет чёрная дыра.
            if (underBuilding && !atlas.fromPng()) continue;
            const float dx = float(cx) * scale - cam.x + offX;
            if (dx > kWidth || dx + scale < 0) continue;
            const SDL_FRect dst{dx, dy, scale, scale};
            // Вода анимируется: базовые тайлы 56..60 заменяются кадрами.
            const int t = underBuilding ? 1 : br::terrainAnimatedTile(
                br::resolveTile(map, cx, cy), waterPhase);
            const SDL_FRect src = atlas.srcRect(t);
            SDL_RenderTexture(ren, atlas.texture(), &src, &dst);
        }
    }

    // Слой 2: объекты — здания и юниты вместе, снизу вверх по нижней
    // границе. Так юнит, стоящий ниже здания, перекрывает его низ, а
    // стоящий выше — уходит за него.
    items.clear();
    items.reserve(blocks.size() + sim.units.size());
    for (std::size_t i = 0; i < blocks.size(); ++i)
        items.push_back({float(blocks[i].cy + 1) * scale, 0, i});
    for (std::size_t i = 0; i < sim.units.size(); ++i) {
        // Мёртвых тоже рисуем: труп лежит 60 тиков, иначе юнит исчезает
        // мгновенно и кажется, что он «ушёл под землю».
        // Нижняя граница — центр юнита в пикселях мира.
        float bottom = float(sim.units[i].y) / float(br::kSubPixel) *
                       float(cam.zoom);

        // Юнит внутри блока здания должен быть виден: иначе дом рисуется
        // после него и закрывает. Сдвигаем такой юнит в конец очереди.
        for (const br::BuildingBlock& b : blocks) {
            const int ux = sim.units[i].x / br::kCellUnits;
            const int uy = sim.units[i].y / br::kCellUnits;
            const int hi = (b.size == 3) ? 1 : 0;
            if (ux >= b.cx - 1 && ux <= b.cx + hi &&
                uy >= b.cy - 1 && uy <= b.cy + hi) {
                bottom += 100000.0f;
                break;
            }
        }
        items.push_back({bottom, 1, i});
    }
    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b) {
                  if (a.bottom != b.bottom) return a.bottom < b.bottom;
                  return a.kind < b.kind;   // при равенстве здание ниже юнита
              });

    const br::View view{cam.x, cam.y, cam.zoom, offX, offY};
    for (const Item& it : items) {
        if (it.kind == 0) {
            br::drawBuilding(ren, map, atlas, buildingFrames, blocks[it.index],
                             view, waterPhase);
            continue;
        }
        const br::UnitState& u = sim.units[it.index];
        // Враг в неразведанной/невидимой клетке не рисуется.
        if (fog && fogEnabled && u.alive && u.owner != sim.playerSide &&
            !br::fogVisible(*fog, u.x / br::kCellUnits,
                            u.y / br::kCellUnits))
            continue;
        // Позиция в 1/256 пикселя -> пиксели мира -> экран.
        // Рабочий внутри шахты: в оригинале он исчезает с карты (ZZ7->ZZ57).
        // Проверка стоит до заливки «бумаги», иначе белый квадрат юнита
        // закрывал бы центральный тайл рудника.
        if (u.inside) continue;

        const float wx = float(u.x) / float(br::kSubPixel);
        const float wy = float(u.y) / float(br::kSubPixel);
        const float unitScale = float(cam.zoom);
        const float px = wx * unitScale - cam.x + offX - scale / 2.0f;
        const float py = wy * unitScale - cam.y + offY - scale / 2.0f;
        if (px + scale < 0 || py + scale < 0 || px > kWidth || py > kHeight) continue;

        // Палитра стороны: бумага (фон клетки) и чернила (тело).
        const br::SidePalette& pal = catalog.paletteOf(u.owner);
        // Ячейка атласа 24×24 при клетке 16: крупные юниты выходят за
        // клетку, обычные стоят на её нижней границе. Держим низ по клетке.
        const float uh = scale * float(br::UnitAtlas::kCell) /
                         float(br::Tileset::kTileSide);
        const SDL_FRect dst{px - (uh - scale) / 2.0f, py + scale - uh, uh, uh};

        // Фон клетки юнита — «бумага» из палитры стороны. Для внешних
        // спрайтов фон не заливаем: у них свои цвета и прозрачность.
        const bool ext = units.isExternal(u.type);
        if (!ext) {
            const SDL_FRect paperRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, Uint8((pal.paper >> 16) & 0xFF),
                                   Uint8((pal.paper >> 8) & 0xFF),
                                   Uint8(pal.paper & 0xFF), 255);
            SDL_RenderFillRect(ren, &paperRect);
        }

        // Тело юнита — «чернила»: белая текстура, окрашенная в цвет палитры.
        // Внешний спрайт рисуем как есть, встроенный — в цвете чернил.

        const bool corpse = !u.alive;

        // Труп рисуется отдельным спрайтом и проходит фазы гниения:
        // вид лежит в u.corpseView. Обычный труп — 16x16 в клетку,
        // катапульта — 24x24, на полторы клетки.
        if (corpse && corpseAtlas && corpseAtlas->texture() && u.corpseView >= 0) {
            SDL_Texture* ctex = corpseAtlas->textureFor(corpseTable, u.corpseView);
            if (!ctex) continue;
            const bool big = corpseAtlas->isBig(corpseTable, u.corpseView);
            const SDL_FRect csrc =
                corpseAtlas->srcRect(corpseTable, u.corpseView);
            const float cw = big ? scale * 1.5f : scale;
            const float ch = cw;
            const SDL_FRect cdst{px + (scale - cw) * 0.5f, py + scale - ch,
                                 cw, ch};
            if (!corpseAtlas->fromPngFor(corpseTable, u.corpseView))
                SDL_SetTextureColorMod(ctex, 150, 140, 120);
            SDL_RenderTexture(ren, ctex, &csrc, &cdst);
            if (!corpseAtlas->fromPngFor(corpseTable, u.corpseView))
                SDL_SetTextureColorMod(ctex, 255, 255, 255);
            continue;
        }

        if (corpse) {
            // Запасной путь: тёмный спрайт юнита, если атласа нет.
            SDL_SetTextureColorMod(units.texture(), 110, 110, 110);
        } else if (ext) {
            SDL_SetTextureColorMod(units.texture(u.owner), 255, 255, 255);
        } else {
            SDL_SetTextureColorMod(units.texture(u.owner), Uint8((pal.ink >> 16) & 0xFF),
                                   Uint8((pal.ink >> 8) & 0xFF),
                                   Uint8(pal.ink & 0xFF));
        }
        // Кадр выбирается по каталогу: направление 0, шаг зависит от типа
        // и от счётчика тиков.
        const br::UnitSprite* desc = catalog.byId(u.type);
        // Кадр удара показываем только на замахе: если держать его всё время
    // боя, юнит «замирает» и анимации не видно.
    const bool attacking = (u.attackPhase == 1);
        // Стоящий юнит не переступает: в оригинале поза стоя статична,
        // шаг анимации меняется только в движении.
        // Анимация шагов идёт и в бою, и при рубке: иначе между ударами
        // спрайт замирает на одном кадре.
        const bool moving = (u.action == br::UnitAction::Move ||
                             u.action == br::UnitAction::Attack ||
                             u.action == br::UnitAction::Harvest);
        const int step = (moving && desc && desc->stepTicks > 0)
                             ? (ticks / desc->stepTicks) % desc->steps
                             : 0;
        const int frame = desc
            ? br::unitFrameIndex(*desc, u.direction, step, attacking)
            : 0;
        const SDL_FRect src = units.srcRect(u.type, frame);
        SDL_RenderTexture(ren, units.texture(u.owner), &src, &dst);
        if (corpse) continue;   // у трупа нет полоски здоровья и рамки

        // Полоска здоровья: у всех выделенных (даже целых) и у раненых.
        // Раньше её видел только «главный» юнит группы — остальные раненые
        // тоже должны показывать здоровье.
        const bool picked =
            std::find(selection.begin(), selection.end(), u.id) != selection.end();
        if (const br::UnitStats* st = rules.unit(u.type)) {
            const bool wounded = st->health > 0 && u.hp < st->health;
            if (wounded || picked) {
                const float ratio = st->health > 0
                                        ? float(u.hp) / float(st->health)
                                        : 0.0f;
                const float barW = scale * 0.9f;
                const float barX = px + scale * 0.05f;
                const float barY = py - 5.0f;
                const SDL_FRect back{barX, barY, barW, 4.0f};
                SDL_SetRenderDrawColor(ren, 20, 20, 20, 230);
                SDL_RenderFillRect(ren, &back);

                float fillW = barW * ratio;
                if (fillW < 1.0f && u.hp > 0) fillW = 1.0f;
                const SDL_FRect fill{barX, barY, fillW, 4.0f};
                Uint8 r = 60, g = 200, b = 60;
                if (ratio < 0.35f) { r = 220; g = 60; b = 60; }
                else if (ratio < 0.7f) { r = 230; g = 200; b = 40; }
                SDL_SetRenderDrawColor(ren, r, g, b, 255);
                SDL_RenderFillRect(ren, &fill);
            }
        }

        // Выделение: жёлтая рамка вокруг клетки юнита.
        const bool selected =
            std::find(selection.begin(), selection.end(), u.id) != selection.end();
        if (selected) {
            const SDL_FRect mark{px - 1.0f, py - 1.0f, scale + 2.0f, scale + 2.0f};
            SDL_SetRenderDrawColor(ren, 255, 230, 60, 255);
            SDL_RenderRect(ren, &mark);
        }

        // Номер контрольной группы — в левом нижнем углу спрайта, поверх
        // него. Рисуется для всех юнитов группы, а не только выделенных:
        // иначе в бою номер виден лишь у выбранных.
        const int group =
            (unitGroups && u.id >= 0 && std::size_t(u.id) < unitGroups->size())
                ? (*unitGroups)[std::size_t(u.id)]
                : 0;
        if (hudFont && group > 0) {
            const std::string digit = std::to_string(group % 10);
            const int tw = hudFont->textWidth(digit, 1);
            const SDL_FRect badge{px - 1.0f, py + scale - 10.0f,
                                  float(tw + 3), 11.0f};
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 170);
            SDL_RenderFillRect(ren, &badge);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            hudFont->draw(ren, px + 1.0f, py + scale - 10.0f, 1, digit,
                          SDL_Color{255, 230, 60, 255});
        }

        if (gDebugCells) {
            // Рамка самой клетки: по ней видно, совпадает ли спрайт с клеткой.
            const SDL_FRect cellRect{px, py, scale, scale};
            SDL_SetRenderDrawColor(ren, 255, 0, 0, 255);
            SDL_RenderRect(ren, &cellRect);
        }
    }
    SDL_SetTextureColorMod(units.texture(), 255, 255, 255);

    // Снаряды: летят от стрелка к цели (визуально, см. ShotEffect).
    if (effectAtlas && effectAtlas->valid() && effects) {
        const float es = float(cam.zoom);
        for (const br::ShotEffect& e : sim.effects) {
            if (fog && fogEnabled &&
                !br::fogVisible(*fog, e.x0 / br::kCellUnits,
                                e.y0 / br::kCellUnits) &&
                !br::fogVisible(*fog, e.x1 / br::kCellUnits,
                                e.y1 / br::kCellUnits))
                continue;
            const float t =
                e.duration > 0 ? float(e.ticks) / float(e.duration) : 1.0f;
            const float wx =
                float(e.x0 + int((e.x1 - e.x0) * t)) / float(br::kSubPixel);
            const float wy =
                float(e.y0 + int((e.y1 - e.y0) * t)) / float(br::kSubPixel);
            const float ex = wx * es - cam.x + offX;
            const float ey = wy * es - cam.y + offY;
            const SDL_FRect src = effectAtlas->srcRect(*effects, e.sprite, e.frame);
            if (src.w <= 0.0f || src.h <= 0.0f) continue;

            Uint8 alpha = 255;
            float sizeScale = 1.0f;
            if (e.isImpact) {
                // Дым расширяется и плавно растворяется во второй половине.
                sizeScale = 1.0f + 0.25f * t;
                if (t > 0.5f) {
                    const float fade =
                        std::clamp(1.0f - (t - 0.5f) * 2.0f, 0.0f, 1.0f);
                    alpha = Uint8(fade * 255.0f);
                }
            }
            SDL_SetTextureAlphaMod(effectAtlas->texture(), alpha);

            const float drawW = src.w * es * sizeScale;
            const float drawH = src.h * es * sizeScale;
            const SDL_FRect dst{ex - drawW / 2.0f, ey - drawH / 2.0f,
                                drawW, drawH};
            SDL_RenderTexture(ren, effectAtlas->texture(), &src, &dst);
        }
        SDL_SetTextureAlphaMod(effectAtlas->texture(), 255);
    }

    // Пламя и дым над повреждёнными зданиями: снизу fire_weak/fire_strong,
    // сверху smoke ровно на 16 px выше, с той же фазой анимации.
    if (effectAtlas && effectAtlas->valid() && effects) {
        const int weakSprite = effects->spriteIndex("fire_weak");
        const int strongSprite = effects->spriteIndex("fire_strong");
        const int smokeSprite = effects->spriteIndex("smoke");
        const float es = float(cam.zoom);
        for (const br::BuildingState& b : sim.buildings) {
            if (!b.alive || b.buildProgress > 0) continue;
            const br::BuildingInfo* bi = rules.building(b.type);
            if (!bi || bi->key == "mine" || bi->health <= 0) continue;
            if (b.hp * 4 >= bi->health * 3) continue;
            if (fog && fogEnabled && !br::fogSeen(*fog, b.cx, b.cy)) continue;

            const bool heavy = (b.hp * 2 < bi->health);
            const int fireIdx =
                (heavy && strongSprite >= 0) ? strongSprite : weakSprite;
            if (fireIdx < 0) continue;

            const float wx = float(b.cx * br::kCellPixels + 8);
            const float wy = float(b.cy * br::kCellPixels + 4);
            const float ex = wx * es - cam.x + offX;
            const float ey = wy * es - cam.y + offY;
            const int frame = (ticks / 4 + b.id) % 3;

            const SDL_FRect fSrc =
                effectAtlas->srcRect(*effects, fireIdx, frame);
            if (fSrc.w > 0.0f && fSrc.h > 0.0f) {
                const SDL_FRect fDst{ex - fSrc.w * es / 2.0f,
                                     ey - fSrc.h * es / 2.0f,
                                     fSrc.w * es, fSrc.h * es};
                SDL_RenderTexture(ren, effectAtlas->texture(), &fSrc, &fDst);
            }

            if (smokeSprite >= 0) {
                const SDL_FRect sSrc =
                    effectAtlas->srcRect(*effects, smokeSprite, frame);
                if (sSrc.w > 0.0f && sSrc.h > 0.0f) {
                    const SDL_FRect sDst{ex - sSrc.w * es / 2.0f,
                                         ey - sSrc.h * es / 2.0f - 16.0f * es,
                                         sSrc.w * es, sSrc.h * es};
                    SDL_RenderTexture(ren, effectAtlas->texture(), &sSrc, &sDst);
                }
            }
        }
    }

    // Затемнение: невидимые клетки гасятся поверх карты и объектов.
    // Ключ --no-fog отключает слой для отладки.
    if (fog && fogEnabled) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        for (int cy = 0; cy < map.height; ++cy) {
            for (int cx = 0; cx < map.width; ++cx) {
                if (br::fogVisible(*fog, cx, cy)) continue;
                const SDL_FRect cell{cx * scale - cam.x + offX,
                                     cy * scale - cam.y + offY, scale, scale};
                if (cell.x + cell.w < 0 || cell.y + cell.h < 0 ||
                    cell.x > kWidth || cell.y > kHeight)
                    continue;
                const bool remember = br::fogSeen(*fog, cx, cy);
                SDL_SetRenderDrawColor(ren, 0, 0, 0, remember ? 130 : 255);
                SDL_RenderFillRect(ren, &cell);
            }
        }
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    }
}


