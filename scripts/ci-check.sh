#!/usr/bin/env bash
# Проверки, которые ловят два класса инцидентов:
#   1) битый UTF-8 в исходниках (PowerShell-замены, cp1251);
#   2) тест, который «не выполнился» (make не пересобрал после restore).
#
# Использование: ./scripts/ci-check.sh [build-dir]
# Требования: git, cmake, ctest; iconv или python3 для проверки UTF-8.
set -euo pipefail

BUILD_DIR="${1:-build}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

echo "== UTF-8 в исходниках =="
bad=0
while IFS= read -r f; do
    if command -v iconv >/dev/null 2>&1; then
        iconv -f UTF-8 -t UTF-8 "$f" >/dev/null 2>&1 || {
            echo "  НЕ UTF-8: $f"
            bad=1
        }
    elif command -v python3 >/dev/null 2>&1; then
        python3 -c 'import sys; open(sys.argv[1], "rb").read().decode("utf-8")' \
            "$f" 2>/dev/null || {
            echo "  НЕ UTF-8: $f"
            bad=1
        }
    else
        echo "  нет iconv и python3 — проверка UTF-8 пропущена" >&2
        break
    fi
done < <(git ls-files '*.cpp' '*.h' '*.hpp' '*.cxx' '*.cc')
if [ "$bad" -ne 0 ]; then
    echo "FAIL: есть файлы не в UTF-8"
    exit 1
fi
echo "  ок"

echo "== чистая пересборка =="
cmake --build "$BUILD_DIR" --clean-first

echo "== T8 в ctest -V =="
# -V печатает вывод тестов; если T8 (roles.forest) не запустился — fail.
# Это защита от «44/44», когда объектник новее исходника по mtime.
# Вывод пишем в файл: `ctest -V | grep -q` под pipefail может упасть
# из-за SIGPIPE в ctest, хотя совпадение найдено.
ctest_log="$(mktemp)"
trap 'rm -f "$ctest_log"' EXIT
ctest --test-dir "$BUILD_DIR" -V >"$ctest_log" 2>&1 || true
if ! grep -q 'roles\.forest' "$ctest_log"; then
    echo "FAIL: тест roles.forest не выполнился (сборка устарела?)"
    exit 1
fi
echo "  ок"

echo "== ctest =="
ctest --test-dir "$BUILD_DIR" --output-on-failure
echo "ok"
