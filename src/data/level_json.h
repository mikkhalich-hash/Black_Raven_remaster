// data/level_json — загрузка уровней из JSON (см. docs/chapters/03).
//
// Модуль относится к слою данных: он не зависит от SDL и не играет,
// а только превращает level_*.json в MapData (для ядра) и LevelFile
// (метаданные для игры). Ядро (core) о JSON-уровнях ничего не знает.
//
// Зависимости: core/json.h, core/map.h, core/level_file.h, <filesystem>.
// Потокобезопасность: только чтение; каждый вызов работает со своими данными.
#pragma once

#include <string>
#include <vector>

#include "core/assets.h"
#include "core/error.h"
#include "core/expected.h"
#include "core/level_file.h"
#include "core/map.h"

namespace br {
namespace data {

// Читает один уровень.
//
// Вход: path — путь к level_*.json.
// Выход: пустая строка при успехе; иначе текст ошибки (с путём и полем).
// Побочные эффекты: заполняет map и meta; при ошибке map недействительна.
// Документ уровня: карта и её метаданные (заполняются loadLevelJson).
struct LevelDocument {
    MapData map;
    LevelFile meta;
};

[[nodiscard]] tl::expected<LevelDocument, LoadError> loadLevelJson(
    const std::string& path);

// Сканирует каталог уровней и возвращает метаданные всех валидных файлов.
//
// Вход: dir — каталог (обычно assets/levels).
// Выход: пустая строка при успехе; иначе ошибка каталога. out сортируется
//        по кампании, затем по номеру миссии.
std::string scanLevels(const std::string& dir, std::vector<LevelFile>& out);

// Сканирует уровни с учётом модов.
std::string scanLevels(const AssetManifest& manifest,
                       std::vector<LevelFile>& out);

// Собирает путь level_<campaign>_<NN>.json для номера 1..99.
std::string levelPath(const std::string& dir, const std::string& campaign,
                      int number);

// Путь к уровню с учётом модов.
std::string levelPath(const AssetManifest& manifest,
                      const std::string& campaign, int number);

}  // namespace data
}  // namespace br
