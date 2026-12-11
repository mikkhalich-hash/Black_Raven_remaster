// core/load_util — реализация.
#include "core/load_util.h"

#include <utility>

#include "core/file_io.h"

namespace br {

tl::expected<json::Value, LoadError> loadJsonFile(const std::string& path) {
    if (!fileExistsUtf8(path)) {
        return tl::unexpected(LoadError{LoadError::Code::NotFound, path, {},
                                        "файл не найден"});
    }

    json::Value root;
    std::string parseErr;
    if (!json::parseFile(path, root, parseErr)) {
        // parseFile возвращает "<path>: <ошибка>". Префикс пути уже в
        // LoadError.path; отделяем, чтобы старая обёртка не печатала
        // путь дважды.
        const std::string prefix = path + ": ";
        if (parseErr.compare(0, prefix.size(), prefix) == 0)
            parseErr = parseErr.substr(prefix.size());
        return tl::unexpected(LoadError{LoadError::Code::ParseError, path, {},
                                        std::move(parseErr)});
    }

    return root;
}

}  // namespace br
