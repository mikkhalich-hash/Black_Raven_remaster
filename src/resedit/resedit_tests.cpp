#include "resedit/resedit_tests.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "core/file_io.h"
#include "resedit/palette.h"
#include "resedit/effects_document.h"
#include "resedit/corpse_images_document.h"
#include "resedit/json_text_document.h"
#include "resedit/spellbook_document.h"
#include "resedit/tile_document.h"
#include "resedit/tile_metadata_document.h"
#include "resedit/unit_rules_document.h"
#include "resedit/unit_sprite_document.h"

namespace re {
namespace {

int failures = 0;
int checks = 0;

void check(const char* name, bool ok) {
    ++checks;
    if (ok) {
        std::printf("  ок: %s\n", name);
    } else {
        ++failures;
        std::printf("  ОШИБКА: %s\n", name);
    }
}

std::string pathText(const std::filesystem::path& path) {
    const std::u8string u8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

bool copyFile(const std::filesystem::path& from,
              const std::filesystem::path& to) {
    std::error_code ec;
    std::filesystem::create_directories(to.parent_path(), ec);
    if (ec) return false;
    std::filesystem::copy_file(from, to,
                               std::filesystem::copy_options::overwrite_existing,
                               ec);
    return !ec;
}

bool samePalette(const Palette& a, const Palette& b) {
    return a.name == b.name && a.colors == b.colors;
}

bool prepareCopy(const std::filesystem::path& root) {
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root / "assets" / "data", ec);
    if (ec) return false;
    const std::filesystem::path source = std::filesystem::current_path();
    if (!copyFile(source / "assets" / "data" / "tile_rects.json",
                  root / "assets" / "data" / "tile_rects.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "terrain.json",
                  root / "assets" / "data" / "terrain.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "tile_animations.json",
                  root / "assets" / "data" / "tile_animations.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "units_sprites.json",
                  root / "assets" / "data" / "units_sprites.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "units.json",
                  root / "assets" / "data" / "units.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "buildings.json",
                  root / "assets" / "data" / "buildings.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "sounds.json",
                  root / "assets" / "data" / "sounds.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "corpses.json",
                  root / "assets" / "data" / "corpses.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "effects.json",
                  root / "assets" / "data" / "effects.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "spells.json",
                  root / "assets" / "data" / "spells.json"))
        return false;
    if (!copyFile(source / "assets" / "data" / "unit_menu.json",
                  root / "assets" / "data" / "unit_menu.json"))
        return false;
    for (const char* name : {"w1land.png", "w2land.png", "w3land.png",
                             "w4land.png"})
        if (!copyFile(source / "assets" / "sprites" / "tiles" / name,
                      root / "assets" / "sprites" / "tiles" / name))
            return false;
    std::filesystem::copy(source / "assets" / "sprites" / "units",
                          root / "assets" / "sprites" / "units",
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::overwrite_existing,
                          ec);
    if (ec) return false;
    std::filesystem::copy(source / "assets" / "sprites" / "projectiles",
                          root / "assets" / "sprites" / "projectiles",
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::overwrite_existing,
                          ec);
    if (ec) return false;
    std::filesystem::copy(source / "assets" / "sprites" / "corpses",
                          root / "assets" / "sprites" / "corpses",
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::overwrite_existing,
                          ec);
    if (ec) return false;
    return true;
}

}  // namespace

int runReseditTests() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    failures = 0;
    checks = 0;
    std::printf("resedit: автономные проверки\n");

    // 1. Палитры и их два формата.
    Palette palette;
    palette.name = "Тестовая";
    palette.colors = {
        {0, 0, 0, 255}, {85, 170, 0, 255}, {10, 20, 30, 128},
    };
    const std::filesystem::path root =
        std::filesystem::current_path() / "build" / "ctest_resedit_core";
    const std::filesystem::path temp = root / "palette";
    std::error_code ec;
    std::filesystem::create_directories(temp, ec);
    check("палитра: временная папка создана", !ec);
    const std::string jsonPath = pathText(temp / "test.json");
    const std::string gplPath = pathText(temp / "test.gpl");
    std::string error;
    bool alphaDropped = false;
    check("палитра: JSON сохранён",
          savePaletteFile(jsonPath, palette, error) && error.empty());
    Palette loaded;
    check("палитра: JSON прочитан", loadPaletteFile(jsonPath, loaded, error));
    check("палитра: JSON совпал с исходной", samePalette(loaded, palette));

    check("палитра: GPL сохранён",
          savePaletteFile(gplPath, palette, error, &alphaDropped) &&
              error.empty());
    check("палитра: потеря альфы в GPL отмечена", alphaDropped);
    loaded = Palette{};
    check("палитра: GPL прочитан", loadPaletteFile(gplPath, loaded, error));
    check("палитра: GPL сохраняет RGB, но не альфу", loaded.colors.size() == 3 &&
              loaded.colors[1] == Color{85, 170, 0, 255} &&
              loaded.colors[2] == Color{10, 20, 30, 255});
    Color parsed;
    check("палитра: hex #RRGGBBAA", parseHexColor("#0A141E80", parsed) &&
              parsed == Color{10, 20, 30, 128});
    check("палитра: неверный hex отклонён",
          !parseHexColor("#12345", parsed));
    Palette narrow;
    narrow.colors = {{0, 0, 0, 255}, {255, 255, 255, 255}};
    check("палитра: ближайший цвет",
          nearestPaletteColor(Color{230, 240, 220, 255}, narrow) == 1);
    Palette transparent;
    transparent.colors = {{255, 0, 0, 0}};
    check("палитра: прозрачные цвета не участвуют",
          nearestPaletteColor(Color{1, 2, 3, 255}, transparent) < 0);

    // 2. Загрузка реальных данных без изменения файлов.
    TileDocument source;
    error.clear();
    check("тайлы: реальные данные загружены", source.load("assets", error));
    check("тайлы: четыре набора", source.sets.size() == 4);
    int w3Tiles = 0;
    int w1Index = -1;
    for (std::size_t i = 0; i < source.sets.size(); ++i) {
        if (source.sets[i].key == "w1land") w1Index = int(i);
        if (source.sets[i].key == "w3land")
            for (const auto& r : source.sets[i].rects)
                if (r) ++w3Tiles;
    }
    check("тайлы: w3land содержит 98 записей", w3Tiles == 98);
    check("тайлы: источник не считается изменённым", !source.dirty());
    const std::vector<std::string> sourceIssues = source.validate();
    check("тайлы: проверка реальных данных без ошибок",
          std::none_of(sourceIssues.begin(), sourceIssues.end(),
                       [](const std::string& s) {
                           return s.rfind("Ошибка:", 0) == 0;
                       }));

    // 3. Копия ресурсов: пиксели, история, прямоугольники, сохранение.
    check("тайлы: временная копия assets подготовлена", prepareCopy(root));
    TileDocument doc;
    error.clear();
    check("тайлы: временная копия загружена",
          doc.load(pathText(root / "assets"), error));
    if (w1Index >= 0 && w1Index < int(doc.sets.size())) {
        TileSetData& set = doc.sets[std::size_t(w1Index)];
        int tile = -1;
        for (std::size_t i = 0; i < set.rects.size(); ++i)
            if (set.rects[i] && set.rects[i]->w >= 16 && set.rects[i]->h >= 16) {
                tile = int(i);
                break;
            }
        check("тайлы: выбран существующий тайл", tile >= 0);
        if (tile >= 0) {
            const TileRect rect = *set.rects[std::size_t(tile)];
            const Color before = pixelAt(set.image, rect.x, rect.y);
            const Color replacement{1, 2, 3, 255};
            if (before == replacement) {
                check("тайлы: исходный пиксель отличается", false);
            } else {
                check("кисть: пиксель изменён",
                      doc.paintBrush(w1Index, tile, 0, 0, replacement, 1));
                check("кисть: новый цвет на месте",
                      pixelAt(set.image, rect.x, rect.y) == replacement);
                check("история: после изменения есть Undo", doc.canUndo());
                check("история: Undo выполнен", doc.undo());
                check("история: Undo вернул пиксель",
                      pixelAt(doc.sets[std::size_t(w1Index)].image, rect.x,
                              rect.y) == before);
                check("история: Undo до сохранённого снимает dirty",
                      !doc.dirty());
                check("история: Redo выполнен", doc.redo());
                check("история: Redo вернул пиксель",
                      pixelAt(doc.sets[std::size_t(w1Index)].image, rect.x,
                              rect.y) == replacement);
            }

            TileRect changed = rect;
            changed.x += 1;
            changed.y += 1;
            check("тайлы: прямоугольник внутри листа принят",
                  doc.setTileRect(w1Index, tile, changed, error));
            TileRect outside = rect;
            outside.x = doc.sets[std::size_t(w1Index)].image.width - 1;
            outside.w = 16;
            check("тайлы: прямоугольник вне листа отклонён",
                  !doc.setTileRect(w1Index, tile, outside, error) &&
                      !error.empty());

            const auto backupsRoot = root / "saves" / "resedit_backups";
            error.clear();
            check("сохранение: изменённые файлы записаны",
                  doc.save(error) && error.empty());
            check("сохранение: после записи dirty снят", !doc.dirty());
            int backups = 0;
            if (std::filesystem::exists(backupsRoot)) {
                for (const auto& entry :
                     std::filesystem::directory_iterator(backupsRoot))
                    if (entry.is_directory()) ++backups;
            }
            check("сохранение: резервные копии созданы", backups == 1);
            TileDocument reloaded;
            error.clear();
            check("сохранение: копия повторно загружена",
                  reloaded.load(pathText(root / "assets"), error));
            check("сохранение: изменённый прямоугольник сохранился",
                  reloaded.sets[std::size_t(w1Index)].rects[std::size_t(tile)] &&
                      *reloaded.sets[std::size_t(w1Index)]
                           .rects[std::size_t(tile)] == changed);
            check("сохранение: Undo после записи снова помечает dirty",
                  doc.undo() && doc.dirty());
        }
    }

    // 4. Перекраска: ближайший цвет и сохранение альфы.
    TileDocument recolorDoc;
    error.clear();
    check("перекраска: копия загружена",
          recolorDoc.load(pathText(root / "assets"), error));
    if (w1Index >= 0 && w1Index < int(recolorDoc.sets.size())) {
        TileSetData& set = recolorDoc.sets[std::size_t(w1Index)];
        int tile = -1;
        for (std::size_t i = 0; i < set.rects.size(); ++i)
            if (set.rects[i] && set.rects[i]->w >= 16 && set.rects[i]->h >= 16) {
                tile = int(i);
                break;
            }
        if (tile >= 0) {
            Palette blackWhite;
            blackWhite.name = "Ч/Б";
            blackWhite.colors = {{0, 0, 0, 255}, {255, 255, 255, 255}};
            const RgbaImage beforeImage =
                recolorDoc.sets[std::size_t(w1Index)].image;
            const int changed =
                recolorDoc.recolorTile(w1Index, tile, blackWhite);
            check("перекраска: пиксели изменились", changed > 0);
            bool onlyPalette = true;
            bool alphaKept = true;
            const auto& current = recolorDoc.sets[std::size_t(w1Index)];
            const TileRect rect = *current.rects[std::size_t(tile)];
            for (int y = 0; y < rect.h; ++y)
                for (int x = 0; x < rect.w; ++x) {
                    const Color now = pixelAt(current.image, rect.x + x,
                                              rect.y + y);
                    const Color was = pixelAt(beforeImage, rect.x + x,
                                              rect.y + y);
                    if (now.a != was.a) alphaKept = false;
                    if (now.a == 0) continue;
                    if (!((now.r == 0 && now.g == 0 && now.b == 0) ||
                          (now.r == 255 && now.g == 255 && now.b == 255)))
                        onlyPalette = false;
                }
            check("перекраска: результат состоит из цветов палитры",
                  onlyPalette);
            check("перекраска: альфа пикселей сохранена", alphaKept);
            check("перекраска: одна команда Undo", recolorDoc.undo() &&
                      !recolorDoc.dirty());
        }
    }

    // 5. Спрайты юнитов: полосы PNG, метаданные, перекраска кадра.
    UnitSpriteDocument sourceSprites;
    error.clear();
    check("спрайты: реальные данные загружены",
          sourceSprites.load("assets", error));
    check("спрайты: 28 типов", sourceSprites.units.size() == 28);
    bool spriteErrors = false;
    for (const std::string& issue : sourceSprites.validate())
        if (issue.rfind("Ошибка:", 0) == 0) spriteErrors = true;
    check("спрайты: проверка реальных данных без ошибок", !spriteErrors);

    UnitSpriteDocument spriteDoc;
    error.clear();
    check("спрайты: копия загружена",
          spriteDoc.load(pathText(root / "assets"), error));
    const int spriteIndex = spriteDoc.indexById(0);
    check("спрайты: тип 0 найден", spriteIndex >= 0);
    if (spriteIndex >= 0) {
        UnitSpriteData& sprite = spriteDoc.units[std::size_t(spriteIndex)];
        check("спрайты: ширина кадра 16", sprite.frameWidth() == 16);
        const Color before = pixelAt(sprite.image, 0, 0);
        const Color replacement{7, 9, 11, 255};
        check("спрайты: пиксель изменён",
              spriteDoc.paintBrush(spriteIndex, 0, 0, 0, replacement));
        check("спрайты: новый цвет на месте",
              pixelAt(spriteDoc.units[std::size_t(spriteIndex)].image, 0, 0) ==
                  replacement);
        check("спрайты: Undo вернул пиксель",
              spriteDoc.undo() &&
                  pixelAt(spriteDoc.units[std::size_t(spriteIndex)].image,
                          0, 0) == before);

        UnitSpriteMeta meta =
            spriteDoc.units[std::size_t(spriteIndex)].meta;
        meta.stepTicks += 1;
        error.clear();
        check("спрайты: метаданные приняты",
              spriteDoc.setMeta(spriteIndex, meta, error));
        check("спрайты: пиксель снова изменён для записи",
              spriteDoc.paintBrush(spriteIndex, 0, 1, 0, replacement));
        error.clear();
        check("спрайты: изменённые PNG и JSON записаны",
              spriteDoc.save(error) && error.empty());
        check("спрайты: dirty снят после записи", !spriteDoc.dirty());
        UnitSpriteDocument reloaded;
        error.clear();
        check("спрайты: копия повторно загружена",
              reloaded.load(pathText(root / "assets"), error));
        const int reloadedIndex = reloaded.indexById(0);
        check("спрайты: step_ticks сохранился",
              reloadedIndex >= 0 &&
                  reloaded.units[std::size_t(reloadedIndex)].meta.stepTicks ==
                      meta.stepTicks);
        check("спрайты: пиксель сохранился",
              reloadedIndex >= 0 &&
                  pixelAt(reloaded.units[std::size_t(reloadedIndex)].image, 1,
                          0) == replacement);

        UnitSpriteDocument recolorSprites;
        error.clear();
        check("спрайты: документ для перекраски загружен",
              recolorSprites.load(pathText(root / "assets"), error));
        const int ri = recolorSprites.indexById(0);
        if (ri >= 0) {
            const RgbaImage beforeImage =
                recolorSprites.units[std::size_t(ri)].image;
            Palette spriteBw;
            spriteBw.name = "Ч/Б";
            spriteBw.colors = {{0, 0, 0, 255}, {255, 255, 255, 255}};
            const int changed =
                recolorSprites.recolorFrame(ri, 0, spriteBw);
        check("спрайты: перекраска кадра изменила пиксели", changed > 0);
            bool onlyPalette = true;
            bool alphaKept = true;
            const UnitSpriteData& recolored =
                recolorSprites.units[std::size_t(ri)];
            const TileRect rect = recolored.frameRect(0);
            for (int y = 0; y < rect.h; ++y)
                for (int x = 0; x < rect.w; ++x) {
                    const Color now =
                        pixelAt(recolored.image, rect.x + x, rect.y + y);
                    const Color was =
                        pixelAt(beforeImage, rect.x + x, rect.y + y);
                    if (now.a != was.a) alphaKept = false;
                    if (now.a == 0) continue;
                    if (!((now.r == 0 && now.g == 0 && now.b == 0) ||
                          (now.r == 255 && now.g == 255 && now.b == 255)))
                        onlyPalette = false;
                }
            check("спрайты: результат из цветов палитры", onlyPalette);
            check("спрайты: альфа сохранена", alphaKept);
            check("спрайты: одна команда Undo", recolorSprites.undo() &&
                      !recolorSprites.dirty());
        }

        UnitSpriteDocument importSprites;
        error.clear();
        importSprites.load(pathText(root / "assets"), error);
        const int importIndex = importSprites.indexById(0);
        if (importIndex >= 0) {
            RgbaImage replacement =
                importSprites.units[std::size_t(importIndex)].image;
            setPixelRgba(replacement, 0, 0, Color{13, 17, 19, 255});
            error.clear();
            check("спрайты: импорт полосы принят",
                  importSprites.setImage(importIndex, replacement, error));
            check("спрайты: импорт изменил пиксель",
                  pixelAt(importSprites.units[std::size_t(importIndex)].image,
                          0, 0) == Color{13, 17, 19, 255});
            check("спрайты: импорт полосы откатывается",
                  importSprites.undo() &&
                      importSprites.units[std::size_t(importIndex)].image.pixels !=
                          replacement.pixels);
            const std::string newName = "sprites-test-rename";
            check("спрайты: имя изменено через синхронизацию",
                  importSprites.setName(importIndex, newName, error));
            check("спрайты: новое имя видно в модели",
                  importSprites.units[std::size_t(importIndex)].name == newName);
        }
    }

    // 6. Характеристики units.json: правка, история, запись и штатный загрузчик.
    UnitRulesDocument sourceRules;
    error.clear();
    check("юниты: реальные правила загружены",
          sourceRules.load("assets", error));
    check("юниты: 28 типов", sourceRules.units.size() == 28);
    bool ruleErrors = false;
    for (const std::string& issue : sourceRules.validate())
        if (issue.rfind("Ошибка:", 0) == 0) ruleErrors = true;
    check("юниты: проверка реальных правил без ошибок", !ruleErrors);

    UnitRulesDocument rulesDoc;
    error.clear();
    check("юниты: копия правил загружена",
          rulesDoc.load(pathText(root / "assets"), error));
    if (!rulesDoc.units.empty()) {
        const int unitIndex = 0;
        const UnitRuleData original = rulesDoc.units[0].data;
        UnitRuleData changed = original;
        changed.health += 5;
        changed.hireCost += 25;
        changed.requiredBuildings.push_back("sawmill");
        changed.sounds.impact = {2, 8};
        changed.hasRaiseDead = true;
        changed.raiseMana = 55;
        changed.raiseRange = 2;
        error.clear();
        check("юниты: характеристики приняты",
              rulesDoc.setData(unitIndex, changed, error) && error.empty());
        check("юниты: dirty после правки", rulesDoc.dirty());
        check("юниты: Undo вернул характеристики",
              rulesDoc.undo() &&
                  rulesDoc.units[0].data == original && !rulesDoc.dirty());
        check("юниты: Redo вернул правку",
              rulesDoc.redo() && rulesDoc.units[0].data == changed);
        error.clear();
        check("юниты: units.json записан",
              rulesDoc.save(error) && error.empty());
        check("юниты: dirty снят после записи", !rulesDoc.dirty());
        UnitRulesDocument reloadedRules;
        error.clear();
        check("юниты: units.json повторно загружен",
              reloadedRules.load(pathText(root / "assets"), error));
    if (!reloadedRules.units.empty()) {
            const UnitRuleData& r = reloadedRules.units[0].data;
            check("юниты: health сохранился", r.health == changed.health);
            check("юниты: requires сохранился",
                  r.requiredBuildings == changed.requiredBuildings);
            check("юниты: sounds.impact сохранился",
                  r.sounds.impact == changed.sounds.impact);
            check("юниты: raise_dead сохранился",
                  r.hasRaiseDead && r.raiseMana == 55 && r.raiseRange == 2);
            UnitRuleData badReference = r;
            badReference.sounds.hasShot = true;
            badReference.sounds.shot = 999;
            badReference.hasAttackProjectile = true;
            badReference.attackProjectile = 999;
            error.clear();
            if (reloadedRules.setData(0, badReference, error)) {
                bool found = false;
                for (const std::string& issue : reloadedRules.validate())
                    if (issue.find("sounds.shot 999") != std::string::npos)
                        found = true;
                check("юниты: ссылка на отсутствующий звук найдена", found);
                bool projectileFound = false;
                for (const std::string& issue : reloadedRules.validate())
                    if (issue.find("attack_projectile 999") !=
                        std::string::npos)
                        projectileFound = true;
                check("юниты: ссылка на отсутствующий снаряд найдена",
                      projectileFound);
            } else {
                check("юниты: ссылка на отсутствующий звук найдена", false);
            }
        }
        check("юниты: Undo после записи снова помечает dirty",
              rulesDoc.undo() && rulesDoc.dirty());
    }

    // 6.1. Клонирование и удаление созданного типа в обоих документах.
    UnitRulesDocument cloneRules;
    error.clear();
    check("клонирование: правила загружены",
          cloneRules.load(pathText(root / "assets"), error));
    UnitSpriteDocument cloneSprites;
    error.clear();
    check("клонирование: спрайты загружены",
          cloneSprites.load(pathText(root / "assets"), error));
    if (!cloneRules.units.empty() && !cloneSprites.units.empty()) {
        const int sourceRule = 0;
        const int sourceSprite = cloneSprites.indexById(0);
        const std::string cloneName =
            cloneRules.units[0].data.name + " (копия)";
        const int newRule =
            cloneRules.cloneUnit(sourceRule, 40, error);
        const int newSprite = sourceSprite >= 0
            ? cloneSprites.cloneUnit(sourceSprite, 40, cloneName, error)
            : -1;
        check("клонирование: новый тип 40 создан в обоих файлах",
              newRule >= 0 && newSprite >= 0);
        if (newRule >= 0 && newSprite >= 0) {
            check("клонирование: id и имя клона",
                  cloneRules.units[std::size_t(newRule)].id == 40 &&
                      cloneSprites.units[std::size_t(newSprite)].id == 40 &&
                      cloneSprites.units[std::size_t(newSprite)].name ==
                          cloneName);
            error.clear();
            check("клонирование: rules и sprites сохранены",
                  cloneRules.save(error) &&
                      cloneSprites.save(error) && error.empty());
            check("клонирование: PNG нового спрайта создан",
                  br::fileExistsUtf8(pathText(
                      root / "assets" / "sprites" / "units" / "40.png")));
            UnitRulesDocument reloadedClones;
            UnitSpriteDocument reloadedSpriteClones;
            error.clear();
            reloadedClones.load(pathText(root / "assets"), error);
            reloadedSpriteClones.load(pathText(root / "assets"), error);
            int loadedRuleIndex = -1;
            for (std::size_t i = 0; i < reloadedClones.units.size(); ++i)
                if (reloadedClones.units[i].id == 40)
                    loadedRuleIndex = int(i);
            check("клонирование: id 40 читается после перезагрузки",
                  loadedRuleIndex >= 0 &&
                      reloadedSpriteClones.indexById(40) >= 0);
            if (loadedRuleIndex >= 0 &&
                reloadedSpriteClones.indexById(40) >= 0) {
                const int sprite40 = reloadedSpriteClones.indexById(40);
                error.clear();
                check("удаление: id 40 удалён из JSON",
                      reloadedClones.eraseUnit(loadedRuleIndex, error) &&
                          reloadedSpriteClones.eraseUnit(sprite40, error));
                error.clear();
                check("удаление: файлы без id 40 сохранены",
                      reloadedClones.save(error) &&
                          reloadedSpriteClones.save(error) &&
                          error.empty());
                UnitRulesDocument afterDeleteRules;
                UnitSpriteDocument afterDeleteSprites;
                error.clear();
                afterDeleteRules.load(pathText(root / "assets"), error);
                afterDeleteSprites.load(pathText(root / "assets"), error);
                bool rule40 = false;
                for (const UnitRuleRecord& rule : afterDeleteRules.units)
                    if (rule.id == 40) rule40 = true;
                check("удаление: id 40 отсутствует после перезагрузки",
                      !rule40 && afterDeleteSprites.indexById(40) < 0);
            }
        }
    }

    // 7. Дополнительные операции тайлов: импорт PNG и новый тайл.
    TileDocument importTiles;
    error.clear();
    check("тайлы: копия для импорта загружена",
          importTiles.load(pathText(root / "assets"), error));
    int importSet = -1;
    int w3Index = -1;
    for (std::size_t i = 0; i < importTiles.sets.size(); ++i) {
        if (importTiles.sets[i].key == "w1land") importSet = int(i);
        if (importTiles.sets[i].key == "w3land") w3Index = int(i);
    }
    if (importSet >= 0) {
        int importTile = -1;
        for (std::size_t i = 0;
             i < importTiles.sets[std::size_t(importSet)].rects.size(); ++i) {
            const auto& r =
                importTiles.sets[std::size_t(importSet)].rects[i];
            if (r && r->w == 16 && r->h == 16) {
                importTile = int(i);
                break;
            }
        }
        if (importTile >= 0) {
            RgbaImage source;
            source.width = 16;
            source.height = 16;
            source.pixels.assign(16u * 16u * 4u, 0u);
            for (std::size_t i = 0; i < 16u * 16u; ++i) {
                source.pixels[i * 4] = 21;
                source.pixels[i * 4 + 1] = 22;
                source.pixels[i * 4 + 2] = 23;
                source.pixels[i * 4 + 3] = 255;
            }
            error.clear();
            check("тайлы: PNG 16×16 импортирован",
                  importTiles.setTileImage(importSet, importTile, source,
                                           error));
            const TileRect& r = *importTiles.sets[std::size_t(importSet)]
                                     .rects[std::size_t(importTile)];
            check("тайлы: импорт применил пиксели",
                  pixelAt(importTiles.sets[std::size_t(importSet)].image,
                          r.x, r.y) == Color{21, 22, 23, 255});
            check("тайлы: импорт PNG откатывается",
                  importTiles.undo());
            const TileRect& r2 =
                *importTiles.sets[std::size_t(importSet)]
                     .rects[std::size_t(importTile)];
            check("тайлы: прямоугольная заливка",
                  importTiles.paintTileRect(importSet, importTile, 0, 0, 2, 2,
                                            Color{31, 32, 33, 255}));
            check("тайлы: прямоугольная заливка применилась",
                  pixelAt(importTiles.sets[std::size_t(importSet)].image,
                          r2.x + 1, r2.y + 1) == Color{31, 32, 33, 255});
            importTiles.undo();
            std::vector<Color> pixels = {
                {41, 42, 43, 255}, {44, 45, 46, 255},
                {47, 48, 49, 255}, {50, 51, 52, 255}};
            check("тайлы: вставка фрагмента",
                  importTiles.pasteTilePixels(importSet, importTile, 2, 2, 2,
                                              2, pixels));
            check("тайлы: вставка применилась",
                  pixelAt(importTiles.sets[std::size_t(importSet)].image,
                          r2.x + 3, r2.y + 3) == Color{50, 51, 52, 255});
            importTiles.undo();
        }
    }
    if (w3Index >= 0) {
        const int nullBefore = int(std::count_if(
            importTiles.sets[std::size_t(w3Index)].rects.begin(),
            importTiles.sets[std::size_t(w3Index)].rects.end(),
            [](const auto& r) { return !r.has_value(); }));
        int newTile = -1;
        error.clear();
        check("тайлы: новый тайл в пустом слоте создан",
              importTiles.addTile(w3Index, newTile, error) && newTile >= 0);
        if (newTile >= 0) {
            const auto& r = importTiles.sets[std::size_t(w3Index)]
                                .rects[std::size_t(newTile)];
            check("тайлы: новый тайл получил прямоугольник",
                  r && r->w == 16 && r->h == 16);
            if (r)
                check("тайлы: новый тайл прозрачен",
                      pixelAt(importTiles.sets[std::size_t(w3Index)].image,
                              r->x, r->y).a == 0);
            check("тайлы: новый тайл откатывается",
                  importTiles.undo() &&
                      !importTiles.sets[std::size_t(w3Index)]
                           .rects[std::size_t(newTile)]);
        }
        const int nullAfter = int(std::count_if(
            importTiles.sets[std::size_t(w3Index)].rects.begin(),
            importTiles.sets[std::size_t(w3Index)].rects.end(),
            [](const auto& r) { return !r.has_value(); }));
        check("тайлы: Undo вернул пустой слот", nullAfter == nullBefore);
    }

    // 8. Новые id и рост атласа, затем метаданные типа/палитры и анимации.
    if (importSet >= 0) {
        const int oldCount =
            int(importTiles.sets[std::size_t(importSet)].rects.size());
        int newTile = -1;
        error.clear();
        check("тайлы: новый id добавлен в конец",
              importTiles.addTile(importSet, newTile, error) &&
                  newTile == oldCount);
        int appended = newTile >= 0 ? 1 : 0;
        while (appended < 260 &&
               importTiles.sets[std::size_t(importSet)].image.height <= 576) {
            int next = -1;
            error.clear();
            if (!importTiles.addTile(importSet, next, error)) break;
            newTile = next;
            ++appended;
        }
        check("тайлы: новый id виден после добавления",
              newTile >= oldCount &&
                  importTiles.sets[std::size_t(importSet)]
                      .rects[std::size_t(newTile)].has_value());
        check("тайлы: атлас вырос вниз на 16 px",
              importTiles.sets[std::size_t(importSet)].image.height == 592);
        bool tileErrors = false;
        for (const std::string& issue : importTiles.validate())
            if (issue.rfind("Ошибка:", 0) == 0) tileErrors = true;
        check("тайлы: новые прямоугольники валидны",
              !tileErrors &&
                  importTiles.sets[std::size_t(importSet)].rects.size() >
                      std::size_t(oldCount));
        const int tileForAnimation = oldCount;
        TileMetadataDocument metadata;
        error.clear();
        check("metadata: типы и анимации загружены",
              metadata.load(pathText(root / "assets"), error));
        br::TerrainRange& overrideRange =
            metadata.ensureOverride(tileForAnimation);
        overrideRange.kind = "water";
        overrideRange.name = "Новая вода";
        overrideRange.passable = true;
        overrideRange.palette = true;
        overrideRange.paletteGroup = "Тест";
        check("metadata: override типа создан",
              metadata.overrideFor(tileForAnimation) &&
                  metadata.effectivePalette(tileForAnimation));
        if (uint32_t(tileForAnimation) + 2u <
            importTiles.sets[std::size_t(importSet)].rects.size()) {
            br::TileAnimation& animation =
                metadata.ensureAnimation("w1land", tileForAnimation);
            animation.frames = {tileForAnimation, tileForAnimation + 1,
                                tileForAnimation + 2};
            animation.frameMs = 150;
            animation.loop = false;
            metadata.animationsEdited = true;
            error.clear();
            check("metadata: типы и анимации сохранены",
                  metadata.save(error, &importTiles) && error.empty());
            check("metadata: файл анимации читается после сохранения",
                  !metadata.dirty());
            TileMetadataDocument reloaded;
            error.clear();
            check("metadata: файлы перечитаны",
                  reloaded.load(pathText(root / "assets"), error));
            const br::TerrainRange* savedOverride =
                reloaded.overrideFor(tileForAnimation);
            const br::TileAnimation* savedAnimation =
                reloaded.findAnimation("w1land", tileForAnimation);
            check("metadata: override сохранился",
                  savedOverride && savedOverride->kind == "water" &&
                      savedOverride->passable && savedOverride->palette &&
                      savedOverride->paletteGroup == "Тест");
            check("metadata: анимация сохранилась",
                  savedAnimation && savedAnimation->frameMs == 150 &&
                      !savedAnimation->loop &&
                      savedAnimation->frames.size() == 3 &&
                      savedAnimation->frames[2] == tileForAnimation + 2);
            check("metadata: кадр 113 остаётся кадром воды",
                  reloaded.animations.isAnimationFrame("w1land", 113));
            const TileMetadataSnapshot beforeUndo = reloaded.snapshot();
            br::TerrainRange& changed =
                reloaded.ensureOverride(tileForAnimation);
            changed.kind = "stone";
            changed.palette = false;
            reloaded.recordUndo(beforeUndo);
            check("metadata: undo доступен после правки",
                  reloaded.canUndo());
            check("metadata: undo вернул тип и палитру",
                  reloaded.undo() &&
                      reloaded.overrideFor(tileForAnimation)->kind == "water" &&
                      reloaded.overrideFor(tileForAnimation)->palette);
            check("metadata: redo вернул правку",
                  reloaded.redo() &&
                      reloaded.overrideFor(tileForAnimation)->kind == "stone" &&
                      !reloaded.overrideFor(tileForAnimation)->palette);
        }
    }

    // 9. Заклинания: загрузка, копия, правка, проверки ссылок и удаление.
    {
        SpellBookDocument book;
        error.clear();
        check("заклинания: файл загружен",
              book.load(pathText(root / "assets"), error) &&
                  book.spells.size() == 12);
        if (book.spells.size() == 12) {
            check("заклинания: базовый id 10 используется в unit_menu",
                  !book.referenceReason(0).empty());
            const int sourceId = book.spells[0].data.id;
            const int cloneIndex = book.cloneSpell(0, error);
            check("заклинания: копия создана со свободным id",
                  cloneIndex >= 0 &&
                      book.spells[std::size_t(cloneIndex)].data.id == 0);
            if (cloneIndex >= 0) {
                br::SpellDef draft =
                    book.spells[std::size_t(cloneIndex)].data;
                draft.name = "Тестовое заклинание";
                draft.mana = 7;
                draft.minMana = 7;
                draft.range = 3;
                check("заклинания: поля копии изменены",
                      book.setSpell(cloneIndex, draft, error));
                check("заклинания: id базового не изменился",
                      book.spells[0].data.id == sourceId);
                check("заклинания: копия не ссылается на меню",
                      book.referenceReason(cloneIndex).empty());
                check("заклинания: сохранение прошло",
                      book.save(error) && error.empty());
                SpellBookDocument saved;
                error.clear();
                check("заклинания: файл читается после сохранения",
                      saved.load(pathText(root / "assets"), error) &&
                          saved.spells.size() == 13);
                bool found = false;
                for (const SpellRecord& record : saved.spells)
                    if (record.data.id == 0 &&
                        record.data.name == "Тестовое заклинание" &&
                        record.data.mana == 7 && record.data.range == 3)
                        found = true;
                check("заклинания: правка сохранена", found);
                check("заклинания: используемый id удалить нельзя",
                      !saved.eraseSpell(0, error));
                int cloneInSaved = -1;
                for (std::size_t i = 0; i < saved.spells.size(); ++i)
                    if (saved.spells[i].data.id == 0)
                        cloneInSaved = int(i);
                check("заклинания: неиспользуемую копию удалить можно",
                      cloneInSaved >= 0 &&
                          saved.eraseSpell(cloneInSaved, error));
                check("заклинания: после удаления сохранение прошло",
                      saved.save(error) && error.empty());
            }
        }
    }

    // 10. Эффекты и снаряды: PNG-полоса, пиксель, копия и проверка ссылок.
    {
        const std::filesystem::path previousCwd =
            std::filesystem::current_path();
        std::error_code cwdEc;
        std::filesystem::current_path(root, cwdEc);
        EffectDocument effects;
        error.clear();
        check("эффекты: файл и PNG загружены",
              effects.load(pathText(root / "assets"), error) &&
                  effects.sprites.size() == 16 &&
                  effects.projectiles.size() == 14);
        int arrowIndex = -1;
        for (std::size_t i = 0; i < effects.sprites.size(); ++i)
            if (effects.sprites[i].data.id == "arrow_hum") arrowIndex = int(i);
        check("эффекты: стрела arrow_hum 8x8, 4 кадра, 4 направления",
              arrowIndex >= 0 &&
                  effects.sprites[std::size_t(arrowIndex)].data.width == 8 &&
                  effects.sprites[std::size_t(arrowIndex)].data.height == 8 &&
                  effects.sprites[std::size_t(arrowIndex)].data.frames == 4 &&
                  effects.sprites[std::size_t(arrowIndex)].data.directional &&
                  effects.sprites[std::size_t(arrowIndex)].data.directions == 4);
        if (arrowIndex >= 0) {
            check("эффекты: arrow_hum защищён ссылками",
                  !effects.spriteReferenceReason(arrowIndex).empty());
            check("эффекты: пиксель стрелы изменяется",
                  effects.paintBrush(arrowIndex, 0, 0, Color{255, 0, 0, 255}, 1));
            check("эффекты: изменение пикселя помечает dirty",
                  effects.dirty());
            check("эффекты: сохранение PNG и JSON проходит",
                  effects.save(error) && error.empty());
            EffectDocument reloaded;
            error.clear();
            bool pixelSaved = false;
            if (reloaded.load(pathText(root / "assets"), error) &&
                arrowIndex < int(reloaded.sprites.size())) {
                const Color c = pixelAt(
                    reloaded.sprites[std::size_t(arrowIndex)].image, 0, 0);
                pixelSaved = c.r == 255 && c.g == 0 && c.b == 0 && c.a == 255;
            }
            check("эффекты: пиксель стрелы прочитан после сохранения",
                  pixelSaved);
        }
        const int cloneSprite = effects.cloneSprite(0, error);
        check("эффекты: копия спрайта создана с новым id",
              cloneSprite >= 0 &&
                  effects.sprites[std::size_t(cloneSprite)].data.id !=
                      effects.sprites[0].data.id);
        if (cloneSprite >= 0) {
            const std::string clonePng =
                effects.sprites[std::size_t(cloneSprite)].data.png;
            check("эффекты: новый PNG записан при сохранении",
                  effects.save(error) && error.empty() &&
                      std::filesystem::exists(root / clonePng));
            check("эффекты: неиспользуемую копию спрайта удалить можно",
                  effects.eraseSprite(cloneSprite, error));
            check("эффекты: удалённый PNG переносится в бэкап",
                  effects.save(error) && error.empty() &&
                      !std::filesystem::exists(root / clonePng));
        }
        const int cloneProjectile = effects.cloneProjectile(0, error);
        check("эффекты: копия снаряда создана с новым type",
              cloneProjectile >= 0 &&
                  effects.projectiles[std::size_t(cloneProjectile)].data.type !=
                      effects.projectiles[0].data.type);
        if (cloneProjectile >= 0) {
            check("эффекты: неиспользуемую копию снаряда удалить можно",
                  effects.eraseProjectile(cloneProjectile, error) &&
                      effects.save(error) && error.empty());
        }
        check("эффекты: используемый снаряд type 1 удалить нельзя",
              !effects.eraseProjectile(0, error));
        std::filesystem::current_path(previousCwd, cwdEc);
    }

    // 11. JSON-редактор для оставшихся ресурсов.
    {
        JsonTextDocument json;
        error.clear();
        check("json: оставшиеся файлы открыты",
              json.load(pathText(root / "assets"), error) &&
                  json.paths.size() >= 14 && !json.dirty());
        std::string text = json.text();
        const std::string from = "\"health\": 200";
        const std::string to = "\"health\": 201";
        const std::size_t pos = text.find(from);
        if (pos != std::string::npos) {
            text.replace(pos, from.size(), to);
            std::copy(text.begin(), text.end(), json.buffer.begin());
            json.buffer[text.size()] = '\0';
        }
        check("json: правка текста помечает dirty",
              pos != std::string::npos && json.dirty());
        std::string validateError;
        check("json: изменённый JSON синтаксически корректен",
              json.validate(validateError));
        check("json: сохранение проходит", json.save(error) && error.empty());
        JsonTextDocument reloaded;
        error.clear();
        check("json: правка прочитана после повторной загрузки",
              reloaded.load(pathText(root / "assets"), error) &&
                  reloaded.text().find(to) != std::string::npos);
    }

    // 12. Пиксели трупов.
    {
        CorpseImagesDocument corpses;
        error.clear();
        check("трупы: оба PNG загружены",
              corpses.load(pathText(root / "assets"), error) &&
                  corpses.images[0].valid() && corpses.images[1].valid());
        const Color before = pixelAt(corpses.images[0], 0, 0);
        check("трупы: пиксель изменяется",
              corpses.paintBrush(0, 0, 0, Color{1, 2, 3, 255}, 1) &&
                  corpses.dirty());
        check("трупы: сохранение PNG проходит",
              corpses.save(error) && error.empty() && !corpses.dirty());
        CorpseImagesDocument reloaded;
        error.clear();
        bool changed = false;
        if (reloaded.load(pathText(root / "assets"), error)) {
            const Color c = pixelAt(reloaded.images[0], 0, 0);
            changed = c.r == 1 && c.g == 2 && c.b == 3 && c.a == 255;
        }
        check("трупы: пиксель прочитан после сохранения", changed);
        (void)before;
    }

    check("спрайты: предпросмотр замедлен в 2 раза",
          spritePreviewStepTicks(4) == 8 && spritePreviewStepTicks(3) == 6 &&
              spritePreviewStepTicks(8) == 16 &&
              spritePreviewStepTicks(0) == 2);

    std::error_code cleanup;
    std::filesystem::remove_all(root, cleanup);
    std::printf("resedit: проверок %d, ошибок %d\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

}  // namespace re
