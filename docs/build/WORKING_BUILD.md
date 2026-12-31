# Рабочий билд: игра + редактор + все ресурсы

Инструкция для агента/разработчика. Команды выполняются из корня
репозитория (каталога с `CMakeLists.txt`).

Рабочий билд — это каталог, из которого запускаются **blackraven.exe**,
**braeditor.exe** и **braresedit.exe**, и рядом с которым лежат `assets/`
и `SDL3.dll`.
Запускать exe из `build/` без `assets/` нельзя: будет чёрный экран.

---

## 0. Что должно быть установлено

| Компонент | Путь на этой машине |
|---|---|
| w64devkit | `toolchain\w64devkit\bin` |
| SDL3 CMake | `toolchain\SDL3-3.4.20\x86_64-w64-mingw32\lib\cmake\SDL3` |
| Python + Pillow | только для генерации ассетов, для сборки не нужен |

Минимальные проверки:

```powershell
Test-Path "toolchain\w64devkit\bin\g++.exe"
Test-Path "toolchain\SDL3-3.4.20\x86_64-w64-mingw32\lib\cmake\SDL3\SDL3Config.cmake"
```

---

## 1. Конфигурация CMake

Из корня репозитория:

```powershell
$root = (Get-Location).Path
$tc   = "$root\toolchain\w64devkit\bin"
$sdl  = "$root\toolchain\SDL3-3.4.20\x86_64-w64-mingw32\lib\cmake\SDL3"
$env:PATH = "$tc;$env:PATH"

cmake -S $root -B "$root\build" -G "MinGW Makefiles" `
  -DCMAKE_MAKE_PROGRAM="$tc\make.exe" `
  -DCMAKE_C_COMPILER="$tc\gcc.exe" `
  -DCMAKE_CXX_COMPILER="$tc\g++.exe" `
  -DCMAKE_BUILD_TYPE=Release `
  -DSDL3_DIR="$sdl"
```

Переконфигурировать обязательно после:

- добавления нового `.cpp` в `CMakeLists.txt`;
- смены toolchain/SDL3;
- странных ошибок компоновки.

---

## 2. Сборка игры и редактора

```powershell
cmake --build "$root\build" -j 8
```

Первичная конфигурация — `python scripts/configure.py` (сам находит тулчейн
и SDL3); скрипты проверок также сами находят инструменты в
`toolchain/w64devkit/bin`.

Если рядом с компилятором есть `ccache`, CMake подключает его автоматически
(кэш в `build/ccache`; отключить — `-DBR_USE_CCACHE=OFF`).

Должны появиться:

```
build\blackraven.exe
build\braeditor.exe
build\braresedit.exe
build\SDL3.dll
```

Если `SDL3.dll` нет — CMake не нашёл `SDL3_DLL`; проверить `SDL3_DIR`.
DLL также можно взять из:

```
toolchain\SDL3-3.4.20\x86_64-w64-mingw32\bin\SDL3.dll
```

---

## 3. Обязательные проверки

```powershell
$env:SDL_VIDEODRIVER = "dummy"
$env:SDL_AUDIODRIVER = "dummy"

# Полный набор
ctest --test-dir "$root\build" --output-on-failure -j 4

# Ключевые проверки отдельно (запускать из корня репозитория!)
Set-Location $root
.\build\blackraven.exe --core-test
.\build\blackraven.exe --settings-test
.\build\blackraven.exe --validate-data
```

Ожидается:

- `ctest`: 100% passed;
- `--core-test`: «аудит ядра пройден»;
- `--settings-test`: «настройки: ок»;
- `--validate-data`: без ошибок.

Редактор:

```powershell
Set-Location $root
.\build\braeditor.exe --map assets\data\maps\w101_s4.brmap --shot "$env:TEMP\editor.bmp"
```

Ожидается код 0 и созданный BMP.

---

## 4. Сборка каталога поставки

Исторический `dist\BlackRaven` — замороженный архив, его не изменять.
Актуальная поставка собирается скриптом:

```powershell
python scripts/package_release.py --force
```

Каталог по умолчанию — `release\BlackRaven-release-YYYY-MM-DD-HHMM` (дата и время упаковки;
другой можно указать аргументом). Скрипт отказывается писать в `dist\`, берёт
из `build\` `blackraven.exe`, `braeditor.exe`, `braresedit.exe`, `SDL3.dll`,
из корня — `settings.example.json`, `docs\HOWTO_PLAY.md`, `LICENSE`,
`NOTICE.md`, а тексты сторонних лицензий — в `licenses\SDL3.txt` и
`licenses\DearImGui.txt`. Каталог `assets\` копируется целиком; скрипт пишет
`SHA256SUMS.txt`. Перед сборкой `build\` должен быть собран.

Проверить:

```powershell
Get-ChildItem release\BlackRaven-release-YYYY-MM-DD-HHMM | Select-Object Name,Length
Test-Path release\BlackRaven-release-YYYY-MM-DD-HHMM\assets\manifest.json
Test-Path release\BlackRaven-release-YYYY-MM-DD-HHMM\SHA256SUMS.txt
```

В поставку не попадают:

- `settings.json` — пользовательские настройки;
- `progress.json` — прогресс кампании;
- `saves/` — каталог сейвов (основные и быстрые слоты, метаданные);
- `_*.bmp`, `_*.png` — временные скриншоты;
- `merge_split.*`, `merged_out/` — служебный мусор.

### 4.1. ZIP для распространения

Готовый каталог поставки можно упаковать в архив стандартным Python
(без внешних зависимостей):

```powershell
python scripts\package_zip.py --force
```

Скрипт заново собирает `release\BlackRaven-release-YYYY-MM-DD-HHMM` через
`scripts/package_release.py` и создаёт `release\BlackRaven-release-YYYY-MM-DD-HHMM.zip`
с одной верхней папкой `BlackRaven/` (дата и время `YYYY-MM-DD-HHMM` подставляются
автоматически при упаковке). Внутри — тот же источник истины
поставки: `blackraven.exe`, `braeditor.exe`, `braresedit.exe`, `SDL3.dll`, `assets/`,
`settings.example.json`, `docs/HOWTO_PLAY.md`, `LICENSE`, `NOTICE.md`,
`licenses/SDL3.txt`, `licenses/DearImGui.txt`, `SHA256SUMS.txt`.
Исходников (`src/`, `scripts/`, `tests/`, `tools/`, `CMakeLists.txt`),
`third_party/` (в поставке только два перенесённых текста лицензий в `licenses/`),
`.git`, `build/`, сейвов, `settings.json`, `progress.json` и временных файлов
в архиве нет.

Свой путь можно задать позиционным аргументом (`release\Other.zip`) и
каталог поставки — `--dir`; без `--force` скрипт не перезаписывает
существующий каталог или архив. `dist\` запрещён как замороженный
архив. После записи скрипт проверяет целостность ZIP (`testzip`),
число файлов, префикс `BlackRaven/` и печатает размер и SHA-256 архива.

Проверка после упаковки:

```powershell
Get-Item release\BlackRaven-release-YYYY-MM-DD-HHMM.zip | Select-Object Name,Length
python -m zipfile -l release\BlackRaven-release-YYYY-MM-DD-HHMM.zip | Select-Object -First 10
```

**Сопровождение упаковщика обязательно.** `scripts/package_release.py`
задаёт единственный список поставки (`REQUIRED` для файлов из `build/`,
`INCLUDED` в виде пар «источник → путь в поставке» для файлов из корня и
лицензий, плюс `assets/` целиком). В поставку обязательно входят `LICENSE`,
`NOTICE.md`, `licenses/SDL3.txt` и `licenses/DearImGui.txt`. При
добавлении/удалении/переименовании исполняемых файлов, DLL, runtime-ассетов
или включаемых документов обновите этот список и правила
`scripts/package_zip.py`, затем пересоберите ZIP и проверьте его состав.
Правило закреплено в `AGENTS.md` §2.1.

---

## 5. Проверка рабочего каталога

Запускать **из каталога поставки**, иначе ассеты не найдутся:

```powershell
Set-Location "$root\release\BlackRaven"
.\blackraven.exe
```

Проверить вручную:

1. Главное меню открывается, курсор — пиксельный `default`.
2. «Новая игра» → миссия запускается, карта и юниты видны.
3. Панель команд: кейкапы `R T Y U I O`.
4. Настройки → «Клавиши команд» и «Камера и мышь» открываются.
5. В бою курсор меняется: меч на враге, стрелка/выбор на своих.
6. Выход в главное меню возвращает стандартный курсор, игра не падает.

Редактор:

```powershell
Set-Location "$root\release\BlackRaven"
.\braeditor.exe --map assets\data\maps\w101_s4.brmap
```

Проверить:

- карта загрузилась;
- палитра тайлов слева;
- кисти/юниты/здания выбираются;
- сохранение карты работает;
- `--shot` из этого каталога тоже работает.

---

## 6. Быстрая пересборка после правок кода

Одна команда для Windows — инкрементальная сборка, полный набор `ctest`,
затем `package_zip.py --force`:

```bat
build-fast.cmd
```

Батник сам переходит в корень репозитория; `quick_check.py --all` при
отсутствии `build\CMakeCache.txt` выполняет первичную конфигурацию.

```powershell
$root = (Get-Location).Path
$tc   = "$root\toolchain\w64devkit\bin"
$env:PATH = "$tc;$env:PATH"

cmake --build "$root\build" -j 8
ctest --test-dir "$root\build" --output-on-failure -j 4
```

Затем пересобрать поставку (скрипт проверит обязательные файлы и обновит
контрольные суммы):

```powershell
python scripts/package_release.py --force
```

---

## 7. Если что-то не работает

| Симптом | Причина | Действие |
|---|---|---|
| Чёрный экран, меню без графики | запуск не из каталога с `assets/` | `cd release\BlackRaven` |
| «SDL3.dll не найден» | DLL не скопирована | скопировать из toolchain `bin` |
| `No rule to make target` | сборка запущена не из `build` | `cmake --build build` |
| Новый `.cpp` не собирается | CMake не переконфигурирован | повторить шаг 1 |
| Редактор не видит карту | неверный `--map` или cwd | запускать из `release\BlackRaven` |
| Курсоры — системная стрелка | PNG не скопированы/не найдены | проверить `assets\sprites\cursors\*.png` |
| Тест завис | запущен интерактивный режим | использовать только `--*-test`/`ctest` |

---

## 8. Definition of done

Рабочий билд готов, если одновременно выполнено:

- [ ] `cmake --build build` завершился без ошибок;
- [ ] `ctest` — 100%;
- [ ] `--core-test`, `--settings-test`, `--validate-data` — код 0;
- [ ] `braeditor --shot` создал BMP;
- [ ] `release\BlackRaven` содержит `blackraven.exe`, `braeditor.exe`,
      `braresedit.exe`, `SDL3.dll`, `assets/manifest.json`;
- [ ] `SHA256SUMS.txt` проверяет все файлы поставки без расхождений;
- [ ] игра запускается из `release\BlackRaven`, видит карту, звук и курсоры;
- [ ] редактор запускается из `release\BlackRaven` и открывает `w101_s4.brmap`;
- [ ] в поставке нет `settings.json`, `progress.json` и сейвов.
