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

}  // namespace br
