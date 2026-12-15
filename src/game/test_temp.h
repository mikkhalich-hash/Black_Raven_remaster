// game/test_temp — уникальные временные пути для тестов.
//
// Один каталог на процесс: параллельные ctest-процессы не делят временные
// файлы. Каталог создаётся лениво и удаляется при завершении процесса.
#pragma once

#include <chrono>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace br {

struct TestTempRoot {
    std::string path;

    TestTempRoot() {
#if defined(_WIN32)
        const long pid = static_cast<long>(_getpid());
#else
        const long pid = static_cast<long>(getpid());
#endif
        const auto stamp = static_cast<long long>(
            std::chrono::steady_clock::now().time_since_epoch().count());
        path = "build/ctest_tmp/" + std::to_string(pid) + "_" +
               std::to_string(stamp);
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
    }

    ~TestTempRoot() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    TestTempRoot(const TestTempRoot&) = delete;
    TestTempRoot& operator=(const TestTempRoot&) = delete;
};

inline TestTempRoot& testTempRoot() {
    static TestTempRoot root;
    return root;
}

inline std::string testTempPath(const std::string& name) {
    return testTempRoot().path + "/" + name;
}

class TestTempWorkingDir {
public:
    explicit TestTempWorkingDir(const std::string& name) {
        previous_ = std::filesystem::current_path();
        const std::filesystem::path dir =
            std::filesystem::absolute(testTempRoot().path) / name;
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        std::filesystem::current_path(dir, ec);
    }

    ~TestTempWorkingDir() {
        std::error_code ec;
        std::filesystem::current_path(previous_, ec);
    }

    TestTempWorkingDir(const TestTempWorkingDir&) = delete;
    TestTempWorkingDir& operator=(const TestTempWorkingDir&) = delete;

private:
    std::filesystem::path previous_;
};

}  // namespace br
