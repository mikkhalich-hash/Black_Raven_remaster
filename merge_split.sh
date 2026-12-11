#!/usr/bin/env bash
# merge_split.sh — POSIX-аналог merge_split.bat/.ps1.
#
# Использование:
#   ./merge_split.sh [SRC] [DST]
#   SRC  — каталог с исходниками (по умолчанию текущий).
#   DST  — куда писать part_NNN.txt (по умолчанию <каталог скрипта>/merged_out).
#
# Переменные окружения:
#   MAX_BYTES — лимит тома (по умолчанию 419000, как в .bat).
#
# Зависимости: bash 4+ (mapfile), find, sort, wc.
set -euo pipefail

TARGET_DIR="${1:-.}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
OUTPUT_DIR="${2:-$SCRIPT_DIR/merged_out}"
MAX_BYTES="${MAX_BYTES:-419000}"

if [ ! -d "$TARGET_DIR" ]; then
    echo "нет каталога: $TARGET_DIR" >&2
    exit 1
fi

mkdir -p "$OUTPUT_DIR"
TARGET_ABS=$(cd "$TARGET_DIR" && pwd)
OUTPUT_ABS=$(cd "$OUTPUT_DIR" && pwd)

# Очищаем старые тома (как в .ps1).
find "$OUTPUT_ABS" -maxdepth 1 -name 'part_*.txt' -delete

# Те же расширения, что в $IncludeExt из merge_split.ps1.
INCLUDE_NAMES=(
    '*.cpp' '*.c' '*.cc' '*.cxx'
    '*.h' '*.hpp' '*.hh' '*.hxx'
    '*.json' '*.cmake' '*.txt' '*.md'
    '*.py' '*.ps1' '*.bat' '*.sh' '*.glsl' '*.vert' '*.frag'
)

# Те же исключаемые каталоги, что в $ExcludeDirs.
EXCLUDE_NAMES=(
    '.git' '.vs' '.vscode' '.idea'
    'build' 'cmake-build-debug' 'cmake-build-release'
    'out' 'bin' 'obj' 'merged_out' 'third_party' 'external'
)

# Собираем список файлов.
find_args=(\()
for i in "${!EXCLUDE_NAMES[@]}"; do
    [ "$i" -gt 0 ] && find_args+=(-o)
    find_args+=(-name "${EXCLUDE_NAMES[$i]}")
done
find_args+=(\) -type d -prune -o -type f \()
for i in "${!INCLUDE_NAMES[@]}"; do
    [ "$i" -gt 0 ] && find_args+=(-o)
    find_args+=(-name "${INCLUDE_NAMES[$i]}")
done
find_args+=(\) -print)

mapfile -t FILES < <(find "$TARGET_ABS" "${find_args[@]}" | LC_ALL=C sort)

part=1
current_bytes=0
out_file="$OUTPUT_ABS/part_$(printf '%03d' "$part").txt"
: > "$out_file"

total_files=0
tmp_block="$(mktemp)"
trap 'rm -f "$tmp_block"' EXIT

for f in "${FILES[@]}"; do
    # Не включаем сами тома, если OUTPUT_DIR внутри TARGET_DIR.
    case "$f" in "$OUTPUT_ABS"/*) continue ;; esac

    rel="${f#"$TARGET_ABS"/}"

    # Формируем блок во временный файл: cat сохраняет хвостовые
    # переводы строк, $(<"$f") — нет.
    {
        printf '\r\n================================================================================\r\n'
        printf 'FILE: %s\r\n' "$rel"
        printf '================================================================================\r\n'
        cat "$f"
        printf '\r\n'
    } > "$tmp_block"

    block_bytes=$(wc -c < "$tmp_block")

    if [ "$current_bytes" -gt 0 ] && \
       [ $((current_bytes + block_bytes)) -gt "$MAX_BYTES" ]; then
        echo "Создан: $(basename "$out_file") ($(wc -c < "$out_file") байт)"
        part=$((part + 1))
        current_bytes=0
        out_file="$OUTPUT_ABS/part_$(printf '%03d' "$part").txt"
        : > "$out_file"
    fi

    cat "$tmp_block" >> "$out_file"
    current_bytes=$((current_bytes + block_bytes))
    total_files=$((total_files + 1))
done

if [ -s "$out_file" ]; then
    echo "Создан: $(basename "$out_file") ($(wc -c < "$out_file") байт)"
fi
echo "Готово. Всего файлов обработано: $total_files"

# Замечание: в отличие от .ps1, одиночный файл больше MAX_BYTES будет
# вынесен в отдельный том и превысит лимит — так же, как в .ps1.
