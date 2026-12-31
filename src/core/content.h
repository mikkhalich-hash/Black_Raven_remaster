// core/content — загрузка всего игрового содержания одним вызовом.
//
// Зачем. Игра и редактор грузят один и тот же набор: карту, тайлы, местность,
// юнитов, листы спрайтов, правила, ресурсы. Раньше это было продублировано
// в двух `main.cpp` почти одинаковым кодом. Теперь порядок загрузки и тексты
// ошибок живут в одном месте.
//
// Пути берутся из манифеста (`core/assets.h`), поэтому мод может подменить
// любой файл, не меняя код.
//
// Зависимости: core/assets.h, core/map.h, core/terrain.h,
//   core/units.h, core/sprites.h, core/rules.h, core/resources.h.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>

#include "core/assets.h"
#include "core/building_frames.h"
#include "core/error.h"
#include "core/expected.h"
#include "core/corpses.h"
#include "core/effects.h"
#include "core/level.h"
#include "core/level_file.h"
#include "core/sounds.h"
#include "core/tech.h"
#include "core/map.h"
#include "core/mission.h"
#include "core/resources.h"
#include "core/rules.h"
#include "core/spells.h"
#include "core/sprites.h"
#include "core/tasks.h"
#include "core/terrain.h"
#include "core/building_menu.h"
#include "core/tile_animations.h"
#include "core/tile_rects.h"
#include "core/unit_menu.h"
#include "core/units.h"

namespace br {

// Наборы тайлов по роли (из tiles_semantics.json).
struct TileRoles {
    std::vector<int> forest;      // тайлы леса (непроходимые)
    std::vector<int> mineCenter;  // тайлы центра рудника
    // Тайлы забора (целый 64..70 и ломаный 71..72), разрушаемые
    // катапультой и учитываемые как стены ИИ.
    std::vector<int> wall{64, 65, 66, 67, 68, 69, 70, 71, 72};
    std::vector<int> caveExit{5}; // тайлы выхода из пещеры
};

// Всё, что нужно игре и редактору для работы.
struct Content {
    AssetManifest manifest;
    MapData map;
    TerrainData terrain;
    UnitCatalog catalog;
    UnitSheets sheets;
    Rules rules;
    ResourceData resources;
    CorpseTable corpses;
    EffectsData effects;
    SpellBook spells;
    SoundData sounds;
    TechTree tech;
    TileRoles tileRoles;
    Mission mission;
    TaskTexts tasks;
    LevelLimits limits;   // пределы миссии из секции LEVEL
    LevelFile levelFile;  // метаданные JSON-уровня (кампания, MASTER, старт)

    // Блоки зданий и их маска по клеткам, собранные один раз при загрузке.
    // Карта во время игры не меняется, поэтому и drawScene, и initSim
    // используют готовый результат вместо повторного сканирования карты.
    std::vector<BuildingBlock> buildings;
    std::vector<char> buildingMask;

    // Некритичные замечания при загрузке: например, включён мод,
    // каталога которого нет.
    std::vector<LoadError> warnings;

    std::string mapPath;          // откуда прочитана карта
    std::string tilesetId;        // идентификатор набора тайлов
    std::string tilesetPath;      // PNG-лист набора (16×16 тайлы)
    std::string tileRectsPath;    // таблица «тайл -> прямоугольник»
    std::string tileAnimationsPath;

    // Цветные рамки зданий для текущего набора (может быть пусто).
    BuildingFrames buildingFrames;
    TileRects tileRects;
    TileAnimations tileAnimations;
    UnitMenu unitMenu;
    // Кнопки зданий: ключ из building_menu.json имеет приоритет над
    // базовым меню BuildingInfo из buildings.json (см. building_menu.h).
    BuildingMenus buildingMenus;
};

// Загружает содержание.
//
// Логика:
//   1. Читается манифест (по умолчанию assets/manifest.json).
//   2. Проверяется наличие обязательных файлов, о недостающих сообщается
//      списком.
//   3. Читаются местность, правила, ресурсы, карта, набор тайлов,
//      каталог юнитов и листы спрайтов — в этом порядке, потому что
//      номер набора тайлов берётся из карты.
//
// Вход:
//   manifestPath — путь к манифесту;
//   mapPath      — карта; пустая строка означает карту по умолчанию
//                  из манифеста;
//   out          — куда сложить результат;
//   modsOverride — если не пусто, заменяет список модов из
//                  манифеста (ключ --mods);
//   preparedMap  — уже готовая карта (JSON-уровень). Если задана, файл
//                  mapPath не читается, но путь сохраняется для отчётов.
// Выход:
//   пустая строка при успехе; иначе текст ошибки, готовый к печати.
// Побочные эффекты: заполняет out, читает файлы.

// Новая сигнатура: типизированный результат (hybrid-миграция).
//
// Логика — та же. Отличие в возврате: ошибка — LoadError с
// code/category/path/field/message. Для ошибок внутренних загрузчиков
// `category` заполняется подсистемой ("манифест", "местность", ...),
// `path`/`field` пробрасываются из внутреннего LoadError.
//
// ВНИМАНИЕ: на ошибке `warnings` теряются (Content создаётся локально
// и не возвращается). Это соответствует прежнему контракту: старая
// функция возвращала текст ошибки, а `out` был в неопределённом
// состоянии. Если понадобятся warnings при ошибке — отдельный
// overload с `Content& out` + `expected<void, LoadError>`.
[[nodiscard]] tl::expected<Content, LoadError> loadContent(
    const std::string& manifestPath,
    const std::string& mapPath,
    const std::vector<std::string>& modsOverride = {},
    const MapData* preparedMap = nullptr);

// Проверяет наличие всех обязательных ассетов.
//
// Вход: manifest — манифест.
// Выход: список сообщений; пустой список означает «всё на месте».
std::vector<std::string> checkContentAssets(const AssetManifest& manifest);

// Победа в финальной (16-й) миссии любой кампании.
//
// Вход: content — загруженное содержание (нужны levelFile.fromJson,
//   campaign и number); outcome — исход текущей миссии.
// Выход: true, если миссия пройдена и это JSON-уровень номер 16
//   (человеческая или кунгская кампания — одинаково).
//
// По этому признаку сессия не показывает обычный экран конца миссии, а
// сразу запускает финальные титры; выбор ролика (люди/кунги) делает
// вызывающий код по levelFile.campaign.
bool finalCampaignVictory(const Content& content, MissionOutcome outcome);

}  // namespace br
