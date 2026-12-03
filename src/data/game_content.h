// data/game_content — единая загрузка содержания для игры и меню.
//
// Зачем: основная игра умеет стартовать и с .brmap (редактор, старые карты),
// и с level_*.json (кампания ремастера). Игре всё равно, откуда взялся
// MapData, но метаданные уровня должны быть заполнены в обоих случаях.
//
// Модуль склеивает core::loadContent с data::loadLevelJson и не даёт
// разойтись двум путям загрузки (main.cpp и меню перезапуска миссий).
//
// Зависимости: core/content.h, data/level_json.h.
#pragma once

#include <string>
#include <vector>

#include "core/content.h"

namespace br {
namespace data {

// Является ли путь JSON-уровнем (а не .brmap).
bool isLevelJson(const std::string& path);

// Загружает содержание по пути к карте или JSON-уровню.
//
// Вход:
//   manifestPath — assets/manifest.json;
//   path         — .brmap, level_*.json или пустая строка (карта по умолчанию);
//   out          — результат;
//   mods         — переопределение списка модов.
// Выход: пустая строка при успехе; иначе текст ошибки.
// Побочные эффекты: заполняет out.map, out.levelFile, out.mission.
std::string loadGameContent(const std::string& manifestPath,
                            const std::string& path, Content& out,
                            const std::vector<std::string>& mods = {});

// Заполняет метаданные для обычной .brmap-карты (когда JSON-уровня нет).
void fillLegacyLevel(Content& content);

}  // namespace data
}  // namespace br
