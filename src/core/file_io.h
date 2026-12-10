// core/file_io — открытие файлов по UTF-8 пути на Windows и POSIX.
//
// Зачем: std::fopen на Windows использует ANSI-кодовую страницу и не
// находит файлы, если игра установлена в каталог с кириллицей. Здесь
// путь переводится в широкий (std::filesystem) и открывается _wfopen.
//
// Зависимости: <cstdio>, <filesystem>, <string>.
#pragma once

#include <cstdio>
#include <string>

namespace br {

// Открывает файл по UTF-8 пути. mode — как у fopen ("rb", "wb").
// Возвращает nullptr, если файл не открыт.
std::FILE* openFileUtf8(const std::string& path, const char* mode);

// Проверяет существование файла по UTF-8 пути.
bool fileExistsUtf8(const std::string& path);

// Разрешает относительный путь рядом с базовым файлом.
//
// Пример: baseFile = "assets/data/effects.json", relPath = "wmisc.dat" →
// "assets/data/wmisc.dat", если он существует; иначе relPath без изменений.
// Абсолютные пути и пути с ведущим разделителем возвращаются как есть.
std::string resolveRelativePath(const std::string& baseFile,
                                const std::string& relPath);

// Извлекает имя файла без пути и расширения (UTF-8 безопасно).
inline std::string fileStemUtf8(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    std::string base =
        (slash == std::string::npos) ? path : path.substr(slash + 1);
    const std::size_t dot = base.rfind('.');
    if (dot != std::string::npos && dot > 0) base.erase(dot);
    return base;
}

}  // namespace br
