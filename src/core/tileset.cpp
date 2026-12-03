// core/tileset — чтение набора тайлов ландшафта.
//
// Формат подробно описан в core/tileset.h.
//
// Зависимости: <cstdio>.
// Потокобезопасность: не требуется, работа с локальными данными.
#include "core/tileset.h"
#include "core/file_io.h"

#include <cstdio>

namespace br {

// Читает .dat с тайлами. Подробное описание — в tileset.h.
//
// Логика:
//   1. Файл читается целиком.
//   2. Проверяется, что размер ненулевой и кратен 32.
//   3. Байты сохраняются без изменений.
std::string loadTileset(const std::string& path, Tileset& out) {
    FILE* f = openFileUtf8(path, "rb");
    if (!f) return "не открыть файл тайлов: " + path;

    std::vector<std::uint8_t> buf;
    std::uint8_t chunk[4096];
    std::size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        buf.insert(buf.end(), chunk, chunk + n);
    std::fclose(f);

    if (buf.empty()) return "файл тайлов пуст";
    if (buf.size() % Tileset::kTileBytes != 0)
        return "размер файла тайлов не кратен 32";

    out.bytes = std::move(buf);
    out.count = int(out.bytes.size() / Tileset::kTileBytes);
    return {};
}

}  // namespace br
