# Окружение, тулчейн и настройки

Актуально на 2026-12-13 (бета). Всё, что нужно, чтобы собрать проект на
чистой машине, и все места, где хранятся настройки.

## 1. Версии

| Компонент | Версия | Где живёт |
|---|---|---|
| Windows | 10/11 x64 | — |
| w64devkit | 2.11.0 | `toolchain/w64devkit` |
| GCC | 16.2.0 | `toolchain/w64devkit/bin/g++.exe` |
| CMake | 4.4.4 | `toolchain/w64devkit/bin/cmake.exe` |
| SDL3 | 3.4.20, MinGW x86_64 | `toolchain/SDL3-3.4.20/x86_64-w64-mingw32` |
| Python | 3.12+ (проверено на 3.13) | системный |
| numpy, Pillow | только для генераторов ассетов | `pip install -r requirements.txt` (если файл есть) |

Версии для C++ проверяются CMake: `CMAKE_CXX_STANDARD 20`,
`cmake_minimum_required 3.20`.

## 2. Тулчейн

`toolchain/` **не входит в репозиторий** (≈800 МБ, в `.gitignore`). Свежий
клон без него не соберётся — это ожидаемо.

Скачать:

1. **w64devkit 2.11.0** — <https://github.com/skeeto/w64devkit/releases>
2. **SDL3 3.4.20, mingw-сборка** — <https://github.com/libsdl-org/SDL/releases>
   (файл вида `SDL3-devel-3.4.20-mingw.tar.gz`)

Разложить так:

```
toolchain/
  w64devkit/
    bin/            g++.exe, cmake.exe, make.exe
  SDL3-3.4.20/
    x86_64-w64-mingw32/
      lib/cmake/SDL3/SDL3Config.cmake     <- этот путь передаётся в -DSDL3_DIR
      bin/SDL3.dll                        <- копируется к exe при сборке
```

`SDL3_DIR`, на который рассчитывает сборка:
`toolchain/SDL3-3.4.20/x86_64-w64-mingw32/lib/cmake/SDL3`.

## 3. PATH и сборка

Тулчейн не прописывается в систему: добавьте его в `PATH` только на время
сборки:

Для первичной конфигурации проще использовать `python scripts/configure.py`:
он сам находит тулчейн и SDL3. Команда ниже делает то же явно. Скрипты
`ci_check.py`, `quick_check.py`, `check_test_counts.py` находят инструменты
в `PATH` или в `toolchain/w64devkit/bin` и не требуют ручного `PATH`.

```powershell
$env:PATH = "$PWD\toolchain\w64devkit\bin;$env:PATH"
cmake -S . -B build -G "MinGW Makefiles" `
  -DCMAKE_MAKE_PROGRAM="$PWD\toolchain\w64devkit\bin\make.exe" `
  -DCMAKE_C_COMPILER="$PWD\toolchain\w64devkit\bin\gcc.exe" `
  -DCMAKE_CXX_COMPILER="$PWD\toolchain\w64devkit\bin\g++.exe" `
  -DCMAKE_BUILD_TYPE=Release `
  -DSDL3_DIR="$PWD\toolchain\SDL3-3.4.20\x86_64-w64-mingw32\lib\cmake\SDL3"
cmake --build build -j 8
```

Если рядом с компилятором есть `ccache`, CMake подключает его автоматически
(кэш в `build/ccache`; отключить — `-DBR_USE_CCACHE=OFF`). При заданном
`CCACHE_DIR` используется он.

Результат: `build/blackraven.exe`, `build/braeditor.exe`,
`build/braresedit.exe`, `build/SDL3.dll`.

## 4. Переменные окружения

`.env`-файлы не используются: приложение читает переменные процесса.
Удобно задавать в PowerShell перед запуском.

| Переменная | Что делает | Безопасное значение |
|---|---|---|
| `SDL_VIDEODRIVER` | видеодрайвер SDL3; `dummy` — работа без окна (CI, тесты, скриншоты) | пусто (обычное окно) |
| `SDL_AUDIODRIVER` | аудиодрайвер SDL3; `dummy` — звук не открывается | пусто (обычное устройство) |
| `BR_HARVEST_TRACE` | трассировка добычи: состояние рабочего, груз, ходки | пусто (выключено) |
| `BR_UNIT_DUMP` | печать всех юнитов каждый кадр | пусто |
| `BR_ATLAS_DUMP` | сохранить атлас тайлов в BMP; значение — путь | пусто |
| `BR_UNITS_DUMP` | сохранить атлас юнитов в BMP | пусто |
| `BR_GROUP_DEBUG` | печать назначения групп 1…9 | пусто |

`BR_*` — отладочные; в обычной игре не нужны. `--dump`, `--shot` и `--*-test`
покрывают большинство задач без них.

## 5. Настройки игры

`settings.json` — состояние, которое игра пишет сама (громкость, скорость,
разрешение, бинды), рядом с исполняемым файлом/в корне запуска. В git не
хранится; шаблон — `settings.example.json` в корне.

| Поле | Смысл | По умолчанию |
|---|---|---|
| `version` | версия формата (сейчас 2, читается и 1) | `2` |
| `music_volume` | громкость музыки, 0…100 | `60` |
| `sound_volume` | громкость звуков, 0…100 | `80` |
| `game_speed` | скорость игры, % | `100` |
| `fog_of_war` | туман войны: `true` — обычный; `false` — разведанное всегда видно, неизвестное чёрное | `true` |
| `fullscreen`, `resolution`, `ui_scale` | видео | окно, 100 % |
| `command_keys`, `camera_keys` | бинды | см. пример |
| `peasant_mine_search` | автопоиск рудника: 0 выкл, 1 рядом (20/40), 2 шире (40/60), 3 известные (60/80) | `1` |
| `peasant_wait_ticks` | база ожидания при заторе: 15/30/60/100/200 тиков (0.3/0.6/1.2/2/4 с) | `15` |
| `peasant_pass_waiting` | пропускать ожидающих союзников | `false` |

Нет файла или он битый — берутся значения по умолчанию. Проверка чтения и
записи: `build\blackraven.exe --settings-test`.

## 6. Настройки интерфейса и клавиш

| Файл | Что настраивает | Пересборка |
|---|---|---|
| `assets/data/keys.json` | привязки клавиш (нотация SDL: `W`, `LEFT`, `Keypad +`) | не нужна |
| `assets/data/ui.json` | геометрия панели, шрифт, координаты элементов | не нужна |
| `assets/manifest.json` | пути ко всем ассетам, список модов | не нужна |
| `mods/<имя>/` (если создан) | подмена любого файла ассетов | не нужна |

## 7. Типичные ошибки

| Симптом | Причина | Что делать |
|---|---|---|
| `Could not find a package configuration file provided by "SDL3"` | нет `-DSDL3_DIR` или не разложен тулчейн | см. §2–3, переконфигурировать `cmake -S . -B build` |
| `cmake` или `g++` не найдены | `w64devkit\bin` не в `PATH` | `$env:PATH = "$PWD\toolchain\w64devkit\bin;$env:PATH"` |
| `Не найден build\blackraven.exe` | не собрано | `cmake --build build -j 8` |
| Ассеты не найдены, чёрный экран | запуск не из корня репозитория | запускать `run-game.cmd` из корня или указать `--assets` |
| В консоли «РїРѕСЃР»Рµ» вместо русского | консоль не в UTF-8 | `chcp 65001` |
| Тест зависает | запущен интерактивный режим | проверки — только флаги `--*-test`, `--headless` |

## 8. CI

Схема для CI (Windows-раннер): кэшировать `toolchain/` по версии, затем

```powershell
$env:PATH = "$PWD\toolchain\w64devkit\bin;$env:PATH"
cmake --build build -j 8
ctest --test-dir build --output-on-failure
python scripts/ci_check.py build --no-clean -j 8
```

`ci_check.py` проверяет UTF-8 исходников, аудит документации, сборку, T8 и
ctest, а также числа тестов в документах (`scripts/check_test_counts.py`);
exit 0 — успех. Ожидаемые значения ctest на 2026-12-23: 84/84 тестов,
UTF-8 272 файлов. Обновить числа: `python scripts/check_test_counts.py build --fix`.

Быстрый цикл без slow-тестов (метка `slow`: `core`, `campaign_smoke`):
`python scripts/quick_check.py` (сборка + `ctest -LE slow`).
