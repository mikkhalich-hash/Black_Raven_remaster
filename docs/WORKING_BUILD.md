# Рабочий билд: игра + редактор + все ресурсы

Инструкция для агента/разработчика. Репозиторий:

```
D:\src\DeepSeek\BlackRaven_src2
```

Рабочий билд — это каталог, из которого запускаются **blackraven.exe** и
**braeditor.exe** и рядом с которым лежат `assets/` и `SDL3.dll`.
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

## 4. Сборка рабочего каталога

Целевой каталог:

```
D:\src\DeepSeek\BlackRaven_src2\dist\BlackRaven
```

Положить туда:

```
BlackRaven\
  blackraven.exe
  braeditor.exe
  SDL3.dll
  assets\            <- вся папка целиком
  settings.example.json
  HOWTO_PLAY.md      <- необязательно
```

Команды:

```powershell
$root = (Get-Location).Path
$dist = Join-Path $root "dist\BlackRaven"

# Удаляем только точный целевой каталог
if (Test-Path $dist) { Remove-Item -LiteralPath $dist -Recurse -Force }
New-Item -ItemType Directory -Path $dist | Out-Null

Copy-Item "$root\build\blackraven.exe" $dist
Copy-Item "$root\build\braeditor.exe" $dist
Copy-Item "$root\build\SDL3.dll"       $dist
Copy-Item "$root\settings.example.json" $dist
Copy-Item "$root\docs\HOWTO_PLAY.md"  $dist -ErrorAction SilentlyContinue

# assets обязательны целиком: manifest, data, sprites, levels, music,
# sounds, intro, art. Не копируем только служебные merge_split.*.
robocopy "$root\assets" "$dist\assets" /E /XF merge_split.bat merge_split.ps1 | Out-Null
if ($LASTEXITCODE -ge 8) { throw "robocopy assets failed: $LASTEXITCODE" }
# Код 1 у robocopy — норма: файлы скопированы.
```

Проверить размер и наличие ключевых файлов:

```powershell
Get-ChildItem $dist | Select-Object Name,Length
Test-Path "$dist\assets\manifest.json"
Test-Path "$dist\assets\data\maps\w101_s4.brmap"
Test-Path "$dist\assets\sprites\cursors\default.png"
Test-Path "$dist\assets\music"
```

Не копировать в `dist`:

- `settings.json` — пользовательские настройки;
- `progress.json` — прогресс кампании;
- `quicksave_*.json`, `save_*.json` — сейвы;
- `_*.bmp`, `_*.png` — временные скриншоты;
- `merge_split.*`, `merged_out/` — служебный мусор.

---

## 5. Проверка рабочего каталога

Запускать **из каталога dist**, иначе ассеты не найдутся:

```powershell
Set-Location "$root\dist\BlackRaven"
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
Set-Location "$root\dist\BlackRaven"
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

```powershell
$root = (Get-Location).Path
$tc   = "$root\toolchain\w64devkit\bin"
$env:PATH = "$tc;$env:PATH"

cmake --build "$root\build" -j 8
ctest --test-dir "$root\build" --output-on-failure -j 4
```

Затем повторить только копирование exe/DLL в `dist\BlackRaven`:

```powershell
Copy-Item "$root\build\blackraven.exe" "$root\dist\BlackRaven" -Force
Copy-Item "$root\build\braeditor.exe" "$root\dist\BlackRaven" -Force
Copy-Item "$root\build\SDL3.dll"       "$root\dist\BlackRaven" -Force
```

Ассеты копировать заново только если менялись `assets/`.

---

## 7. Если что-то не работает

| Симптом | Причина | Действие |
|---|---|---|
| Чёрный экран, меню без графики | запуск не из каталога с `assets/` | `cd dist\BlackRaven` |
| «SDL3.dll не найден» | DLL не скопирована | скопировать из toolchain `bin` |
| `No rule to make target` | сборка запущена не из `build` | `cmake --build build` |
| Новый `.cpp` не собирается | CMake не переконфигурирован | повторить шаг 1 |
| Редактор не видит карту | неверный `--map` или cwd | запускать из `dist\BlackRaven` |
| Курсоры — системная стрелка | PNG не скопированы/не найдены | проверить `assets\sprites\cursors\*.png` |
| Тест завис | запущен интерактивный режим | использовать только `--*-test`/`ctest` |

---

## 8. Definition of done

Рабочий билд готов, если одновременно выполнено:

- [ ] `cmake --build build` завершился без ошибок;
- [ ] `ctest` — 100%;
- [ ] `--core-test`, `--settings-test`, `--validate-data` — код 0;
- [ ] `braeditor --shot` создал BMP;
- [ ] `dist\BlackRaven` содержит оба exe, `SDL3.dll`, `assets/manifest.json`;
- [ ] игра запускается из `dist\BlackRaven`, видит карту, звук и курсоры;
- [ ] редактор запускается из `dist\BlackRaven` и открывает `w101_s4.brmap`;
- [ ] в `dist` нет `settings.json`, `progress.json` и сейвов.
