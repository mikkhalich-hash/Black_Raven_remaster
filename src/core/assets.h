// core/assets — пути к файлам игры и подмена их модами.
//
// Зачем это нужно. Ассеты грузятся из нескольких мест (игра, редактор,
// инструменты), и до сих пор путь к каждому файлу был зашит строкой в
// каждом исполняемом файле. Теперь путь берётся по имени из манифеста
// `assets/manifest.json`, а мод может подменить любой файл, положив свой
// в `mods/<id>/` с тем же относительным путём.
//
// Порядок поиска файла:
//   1. Моды в обратном порядке списка (последний включённый важнее).
//   2. Основной каталог ассетов.
//   3. Если не нашлось нигде — возвращается путь по умолчанию
//      (вызывающий получит ошибку чтения с внятным текстом).
//
// Зависимости: core/json.h, <string>, <vector>.
// Потокобезопасность: только чтение после загрузки.
#pragma once

#include <string>
#include <vector>

namespace br {

// Манифест ассетов: корень, именованные пути и список модов.
struct AssetManifest {
    std::string root = "assets";             // каталог с файлами игры
    std::string modsDir = "mods";            // каталог с модами
    std::vector<std::string> mods;           // активные моды, по порядку
    std::vector<std::pair<std::string, std::string>> paths;  // имя -> путь

    // Относительный путь по имени.
    //
    // Вход: name — имя из манифеста (например "terrain").
    // Выход: указатель на путь внутри каталога ассетов; nullptr, если имени
    //        нет.
    const std::string* find(const std::string& name) const;
};

// Читает манифест.
//
// Логика:
//   1. Разбирается JSON: root, mods_dir, mods, paths.
//   2. Проверяется, что пути не пустые и имена не повторяются.
//
// Вход: path — путь к manifest.json; out — куда записать.
// Выход: пустая строка при успехе; иначе текст ошибки.
// Побочные эффекты: заполняет out.
std::string loadManifest(const std::string& path, AssetManifest& out);

// Проверяет, что файл существует.
bool assetExists(const std::string& path);

// Разрешает имя ассета в существующий файл с учётом модов.
//
// Логика:
//   1. Имя ищется в манифесте; если имени нет — возвращается пустая строка.
//   2. Моды перебираются в обратном порядке: побеждает последний, у
//      которого файл реально есть.
//   3. Иначе берётся основной каталог.
//
// Вход: manifest — манифест; name — имя ассета.
// Выход: путь к файлу (может не существовать, если нет нигде);
//        пустая строка, если имени нет в манифесте.
std::string resolveAsset(const AssetManifest& manifest, const std::string& name);

// Разрешает произвольный относительный путь с приоритетом модов.
std::string resolveRelativeAsset(const AssetManifest& manifest,
                                 const std::string& relPath);

// Все существующие каталоги для относительного пути: root, затем mods.
std::vector<std::string> resolveAssetDirs(const AssetManifest& manifest,
                                          const std::string& relDir);

// Сообщения о том, чего не хватает.
//
// Логика: по списку имён проверяется наличие разрешённого файла.
//
// Вход: manifest; names — имена ассетов.
// Выход: список строк вида «нет файла: assets/data/sounds.json» или
//        «в манифесте нет ассета <name>».
std::vector<std::string> missingAssets(const AssetManifest& manifest,
                                       const std::vector<std::string>& names);

}  // namespace br
