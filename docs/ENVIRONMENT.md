# Окружение, тулчейн и настройки

Всё, что нужно, чтобы собрать проект на чистой машине, и все места, где
хранятся настройки.

## 1. Версии

| Компонент | Версия | Где живёт |
|---|---|---|
| Windows | 10/11 x64 | — |
| w64devkit | 2.11.0 | `toolchain/w64devkit` |
| GCC | 16.2.0 | `toolchain/w64devkit/bin/g++.exe` |
| CMake | 4.4.4 | `toolchain/w64devkit/bin/cmake.exe` |
| SDL3 | 3.4.20, MinGW x86_64 | `toolchain/SDL3-3.4.20/x86_64-w64-mingw32` |
| Python | 3.12+ (проверено на 3.13) | системный |
| numpy, Pillow | см. `requirements.txt` | `pip install -r requirements.txt` |

Версии для C++ проверяются CMake: `CMAKE_CXX_STANDARD 20`, `cmake_minimum_required 3.20`.

## 2. Тулчейн

`toolchain/` **не входит в репозиторий** (≈800 МБ, в `.gitignore`). Свежий клон
без него не соберётся — это ожидаемо.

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

`scripts/build.cmd` проверяет оба пути и подсказывает, чего не хватает.

## 3. PATH

Тулчейк не прописывается в систему: `scripts/build.cmd` добавляет
`toolchain/w64devkit/bin` в `PATH` только на время сборки. Для ручной сборки:

```bat
set PATH=%CD%\toolchain\w64devkit\bin;%PATH%
```

## 4. Переменные окружения

Шаблон — [`.env.example`](../.env.example). Скопируйте в `.env`; скрипты
`scripts/build.cmd` и `scripts/test-all.cmd` подхватывают его через
`scripts/load-env.cmd`. Приложение читает переменные из процесса — сам файл
`.env` оно не разбирает.

| Переменная | Что делает | Безопасное значение |
|---|---|---|
| `SDL_VIDEODRIVER` | видеодрайвер SDL3; `dummy` — работа без окна (CI, тесты, скриншоты) | пусто (обычное окно) |
| `SDL_AUDIODRIVER` | аудиодрайвер SDL3; `dummy` — звук не открывается | пусто (обычное устройство) |
| `BR_HARVEST_TRACE` | печать трассировки добычи: состояние рабочего, груз, ходки | пусто (выключено) |
| `BR_UNIT_DUMP` | печать всех юнитов каждый кадр: тип, клетка, направление, кадр | пусто |
| `BR_ATLAS_DUMP` | сохранить атлас тайлов в BMP; значение — путь к файлу | пусто |
| `BR_UNITS_DUMP` | сохранить атлас юнитов в BMP; значение — путь к файлу | пусто |
| `BR_GROUP_DEBUG` | печать назначения групп 1…9 при отрисовке рамки | пусто |

Переменные `BR_*` — отладочные, унаследованы от разбора оригинала; в обычной
игре не нужны. `--dump`, `--shot` и `--*-test` покрывают большинство задач без них.

## 5. Настройки игры

`port/settings.json` — состояние, которое игра пишет сама (громкости, скорость),
рядом с исполняемым файлом. В git не хранится: в репозитории лежит шаблон
[`port/settings.example.json`](../port/settings.example.json).

| Поле | Смысл | По умолчанию |
|---|---|---|
| `version` | версия формата | `1` |
| `music_volume` | громкость музыки, 0…100 | `60` |
| `sound_volume` | громкость звуков, 0…100 | `80` |
| `game_speed` | скорость игры, тиков в секунду | `50` |

Нет файла или он битый — берутся значения по умолчанию. Проверка чтения и
записи: `brgame --settings-test`.

## 6. Настройки интерфейса и клавиш

| Файл | Что настраивает | Пересборка |
|---|---|---|
| `port/assets/data/keys.json` | привязки клавиш (имена в нотации SDL: `W`, `LEFT`, `Keypad +`) | не нужна |
| `port/assets/data/ui.json` | геометрия панели, шрифт, координаты элементов | не нужна |
| `port/assets/manifest.json` | пути ко всем ассетам, список модов | не нужна |
| `port/mods/<имя>/` | подмена любого файла ассетов | не нужна |

## 7. Типичные ошибки

| Симптом | Причина | Что делать |
|---|---|---|
| `Could not find a package configuration file provided by "SDL3"` | нет `-DSDL3_DIR` или не разложен тулчейн | см. раздел 2, запустить `scripts\build.cmd` |
| `cmake` или `g++` не найдены | `w64devkit\bin` не в `PATH` | `set PATH=...\toolchain\w64devkit\bin;%PATH%` |
| `Не найден build\brgame.exe` | не собрано | `scripts\build.cmd` |
| Ассеты не найдены, чёрный экран | запуск не из `port/` | запускать через `port\run-game.cmd` |
| В консоли «РїРѕСЃР»Рµ» вместо русского | консоль не в UTF-8 | `chcp 65001` (скрипты делают это сами) |
| Тест зависает | запущен интерактивный режим, а не проверка | проверки — только флаги `--*-test`, `--headless` |

## 8. CI

Схема для CI (Windows-раннер): кэшировать `toolchain/` по версии, затем

```bat
scripts\build.cmd
scripts\test-all.cmd
python port\tools\doc_audit.py
```

Все три команды возвращают 0 при успехе.
