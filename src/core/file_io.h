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

// Атомарно записывает данные в файл по UTF-8 пути.
//
// Логика: данные пишутся во временный файл в том же каталоге, сбрасываются
// на диск и только после успешной записи заменяют целевой файл. При любой
// ошибке целевой файл остаётся прежним, временный удаляется.
//
// Выход: true при успешной замене; false — error (если задан) содержит
// причину.
bool writeFileAtomicallyUtf8(const std::string& path, const std::string& data,
                             std::string* error = nullptr);

// Проверяет существование файла по UTF-8 пути.
bool fileExistsUtf8(const std::string& path);

// Проверяет, что путь относительный и не содержит выхода за пределы
// каталога: без абсолютных корней, без дисков («C:»), без компонента «..».
//
// Вход: path — проверяемый путь.
// Выход: true, если путь безопасен для использования в данных (в том числе
//        в данных мода).
bool isSafeRelativePath(const std::string& path);

// Разрешает относительный путь рядом с базовым файлом.
//
// Пример: baseFile = "assets/data/effects.json", relPath = "wmisc.dat" →
// "assets/data/wmisc.dat", если он существует.
//
// Логика:
//   1. Проверяется isSafeRelativePath(relPath). Небезопасный путь
//      (абсолютный, с «..» или «:») не резолвится — возвращается пустая
//      строка. Это защита от path traversal из данных мода.
//   2. Если рядом с baseFile файла нет — возвращается пустая строка.
//
// Выход: путь к существующему файлу или пустая строка.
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
