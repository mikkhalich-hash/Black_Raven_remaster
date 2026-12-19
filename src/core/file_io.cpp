// core/file_io — реализация.
#include "core/file_io.h"

#include <filesystem>
#include <string>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#endif

namespace br {

namespace {

#ifdef _WIN32
std::wstring widen(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (size <= 1) return {};
    std::wstring wide(std::size_t(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), size);
    wide.resize(std::size_t(size - 1));
    return wide;
}
#endif

}  // namespace

std::FILE* openFileUtf8(const std::string& path, const char* mode) {
    if (path.empty() || !mode) return nullptr;
#ifdef _WIN32
    try {
        const std::wstring wide = widen(path);
        const std::wstring wmode(mode,
                                 mode + std::char_traits<char>::length(mode));
        return _wfopen(wide.c_str(), wmode.c_str());
    } catch (...) {
        return nullptr;
    }
#else
    return std::fopen(path.c_str(), mode);
#endif
}

bool writeFileAtomicallyUtf8(const std::string& path, const std::string& data,
                             std::string* error) {
    const auto fail = [&](const char* what) {
        if (error) *error = what;
        return false;
    };
    if (path.empty()) return fail("пустой путь");

    const std::string tempPath = path + ".tmp";
    std::FILE* f = openFileUtf8(tempPath, "wb");
    if (!f) return fail("не открыть временный файл");
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    if (ok) ok = std::fflush(f) == 0;
#ifdef _WIN32
    if (ok) ok = _commit(_fileno(f)) == 0;
#endif
    if (std::fclose(f) != 0) ok = false;

#ifdef _WIN32
    const std::wstring wideTemp = widen(tempPath);
    if (!ok) {
        DeleteFileW(wideTemp.c_str());
        return fail("не записать временный файл");
    }
    if (!MoveFileExW(wideTemp.c_str(), widen(path).c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(wideTemp.c_str());
        return fail("не заменить целевой файл");
    }
#else
    if (!ok) {
        std::remove(tempPath.c_str());
        return fail("не записать временный файл");
    }
    if (std::rename(tempPath.c_str(), path.c_str()) != 0) {
        std::remove(tempPath.c_str());
        return fail("не заменить целевой файл");
    }
#endif
    return true;
}

bool fileExistsUtf8(const std::string& path) {
    if (path.empty()) return false;
#ifdef _WIN32
    const std::wstring wide = widen(path);
    if (wide.empty()) return false;
    const DWORD attrs = GetFileAttributesW(wide.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES;
#else
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(path), ec);
#endif
}

bool isSafeRelativePath(const std::string& path) {
    if (path.empty()) return false;
    if (path.front() == '/' || path.front() == '\\') return false;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find_first_of("/\\", start);
        const std::string part =
            path.substr(start, end == std::string::npos ? std::string::npos
                                                        : end - start);
        if (part == ".." || part.find(':') != std::string::npos) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

std::string resolveRelativePath(const std::string& baseFile,
                                const std::string& relPath) {
    if (!isSafeRelativePath(relPath)) return std::string();
    const std::size_t slash = baseFile.find_last_of("/\\");
    // baseFile без каталога: ищем рядом — фактически в текущем каталоге.
    if (slash == std::string::npos)
        return fileExistsUtf8(relPath) ? relPath : std::string();
    const std::string candidate = baseFile.substr(0, slash + 1) + relPath;
    return fileExistsUtf8(candidate) ? candidate : std::string();
}

}  // namespace br
