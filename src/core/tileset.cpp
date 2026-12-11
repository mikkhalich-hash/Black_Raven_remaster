// core/tileset — чтение набора тайлов ландшафта.
//
// Формат подробно описан в core/tileset.h.
//
// Зависимости: <cstdio>, core/file_io.h, core/load_util.h.
#include "core/tileset.h"

#include <cstdio>

#include "core/file_io.h"
#include "core/expected.h"

namespace br {

tl::expected<Tileset, LoadError> loadTileset(const std::string& path) {
    if (!fileExistsUtf8(path)) {
        return tl::unexpected(LoadError{LoadError::Code::NotFound, path, {},
                                        "файл тайлов не найден"});
    }
    FILE* f = openFileUtf8(path, "rb");
    if (!f) {
        return tl::unexpected(LoadError{LoadError::Code::IoError, path, {},
                                        "не открыть файл тайлов"});
    }

    std::vector<std::uint8_t> buf;
    std::uint8_t chunk[4096];
    std::size_t n;
    while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
        buf.insert(buf.end(), chunk, chunk + n);
    std::fclose(f);

    if (buf.empty()) {
        return tl::unexpected(LoadError{LoadError::Code::ParseError, path, {},
                                        "файл тайлов пуст"});
    }
    if (buf.size() % Tileset::kTileBytes != 0) {
        return tl::unexpected(LoadError{LoadError::Code::ParseError, path, {},
                                        "размер файла тайлов не кратен 32"});
    }

    Tileset out;
    out.bytes = std::move(buf);
    out.count = int(out.bytes.size() / Tileset::kTileBytes);
    return out;
}

std::string loadTileset(const std::string& path, Tileset& out) {
    auto result = loadTileset(path);
    if (!result) {
        const LoadError& e = result.error();
        std::string text =
            e.path.empty() ? e.message : e.path + ": " + e.message;
        if (!e.field.empty()) text += " (" + e.field + ")";
        return text;
    }
    out = std::move(*result);
    return {};
}

}  // namespace br
