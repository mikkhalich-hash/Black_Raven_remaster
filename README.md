# Чёрный Ворон — PC-ремастер (C++20 / SDL3)

Ремастер классической RTS «Чёрный Ворон» (Black Raven, 1997): цветная 2D-графика,
детерминированная симуляция 50 Гц, современное управление и кампания на 32 уровня.
Механика оригинала восстановлена по архиву `src_BR` и описана в `docs/original/`.

**Статус:** релизная сборка, активная разработка. Актуальное состояние и известные
ограничения — в [`docs/status/BETA_STATUS.md`](docs/status/BETA_STATUS.md).

## Возможности

- 32 JSON-миссии за людей и кунгов, загрузка карт `.brmap`, сохранение и загрузка с CRC32.
- Детерминированная симуляция: движение по A*, бой, площадной урон, экономика, стройка,
  ремонт, производство, исследования, туман, трупы и оживление.
- 12 заклинаний: призывы, огненный дождь, смерч, лечение, огненный пояс, хрустальная
  сфера, зрение и поднятие скелетов.
- ИИ: рабочие, экономика, волны, охрана, маги, осадные орудия.
- Рендер SDL3: цветные атласы, анимации, снаряды и эффекты, миникарта, HUD.
- Редактор карт `braeditor` и редактор ресурсов `braresedit`.

## Быстрый старт

### Требования

- Windows 10/11 x64.
- [w64devkit 2.11.0](https://github.com/skeeto/w64devkit/releases) — GCC, CMake, make.
- [SDL3 3.4.20](https://github.com/libsdl-org/SDL/releases), сборка MinGW x86_64
  (`SDL3-devel-3.4.20-mingw.tar.gz`).
- Python 3.12+ для вспомогательных скриптов (проверено на 3.13).

Тулчейн не хранится в git. Разложите его рядом с проектом:

```text
toolchain/
  w64devkit/
    bin/            g++.exe, cmake.exe, make.exe
  SDL3-3.4.20/
    x86_64-w64-mingw32/
      lib/cmake/SDL3/SDL3Config.cmake
      bin/SDL3.dll
```

Подробности о версиях и переменных окружения — в
[`docs/build/ENVIRONMENT.md`](docs/build/ENVIRONMENT.md).

### Сборка

```powershell
git clone https://github.com/mikkhalich-hash/Black_Raven_remaster.git BlackRaven
cd BlackRaven
python scripts/configure.py
cmake --build build -j 8
```

`scripts/configure.py` сам находит компилятор и SDL3 в `toolchain/`. Результат:
`build/blackraven.exe`, `build/braeditor.exe`, `build/braresedit.exe`, `build/SDL3.dll`.

На Windows также можно запустить `build-fast.cmd`: он выполняет инкрементальную сборку,
полный набор проверок и пересобирает `release/BlackRaven-release-YYYY-MM-DD-HHMM.zip`
(дата и время упаковки подставляются автоматически). Для чистой сборки
сначала нужен `scripts/configure.py`.

### Запуск

```bat
run-game.cmd                :: кампания людей, миссия 1
run-game.cmd --level 5      :: пещерный уровень
run-game.cmd --campaign kung --level 1
run-editor.cmd              :: редактор карт braeditor
run-resedit.cmd             :: редактор ресурсов braresedit
```

## Управление

| Действие | Клавиша / мышь |
|---|---|
| Камера | `W A S D`, стрелки, подведение мыши к краю окна |
| Зум | колесо мыши, `=` / `-` |
| Выделение | ЛКМ; рамка — протяжка ЛКМ |
| Приказ движения | ПКМ по карте |
| Атака | ПКМ по врагу |
| Добыча | ПКМ по лесу/шахте или `H` / `G` |
| Группы | `Ctrl+1..9` — назначить, `1..9` — выбрать |
| Постройка | `B` — дом, ЛКМ — место, ПКМ — отмена |
| Исследования | `R` или `Tab` |
| Пауза | `Esc` |

Полная таблица — в [`docs/HOWTO_PLAY.md`](docs/HOWTO_PLAY.md).

## Проверки

```powershell
$env:SDL_VIDEODRIVER = 'dummy'
$env:SDL_AUDIODRIVER = 'dummy'
ctest --test-dir build --output-on-failure
python scripts/ci_check.py build --no-clean -j 8
```

Набор содержит **84 теста**: данные, уровни, детерминизм, движение, бой, площади,
стройка, экономика, ИИ, магия, сейвы, звук, меню, редактор и smoke-прогон кампании.
Часть `slow`-тестов исключается в `scripts/quick_check.py`.

Полный набор проходит, включая тест `level`: тайлы всех миссий сверяются с
эталонными `.brmap`, а `scripts/ci_check.py` завершается с кодом 0.

## Структура

```text
src/core/     симуляция и правила без SDL
src/data/     загрузка JSON-уровней, контента и сейвов
src/render/   атласы, сцена, камера, звук и музыка (SDL3)
src/ui/       HUD, миникарта, меню, настройки, исследования
src/game/     сессия, ввод, приказы, CLI и автотесты
src/editor/   редактор карт .brmap
src/resedit/  редактор ресурсов braresedit
assets/       данные, уровни, спрайты, музыка, шрифты
docs/         документация ремастера; docs/original/ — реверс оригинала
scripts/      сборка, проверки, упаковка
tests/        smoke-проверки SDL
third_party/  Dear ImGui, tl::expected и лицензии
```

## Документация

- [`docs/status/BETA_STATUS.md`](docs/status/BETA_STATUS.md) — текущее состояние, метрики, ограничения.
- [`docs/architecture/ARCHITECTURE.md`](docs/architecture/ARCHITECTURE.md) — устройство кода.
- [`docs/status/INVARIANTS.md`](docs/status/INVARIANTS.md) — зафиксированные правила поведения.
- [`docs/mechanics/MECHANICS.md`](docs/mechanics/MECHANICS.md) — механика и её связь с оригиналом.
- [`docs/build/ENVIRONMENT.md`](docs/build/ENVIRONMENT.md) — тулчейн и окружение.
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — как предложить изменение.
- [`DEVELOPMENT_SPEC-v4.md`](DEVELOPMENT_SPEC-v4.md) — техническое задание ремастера.

## Лицензия и права

Собственный код, документация и созданные в ремастере материалы
распространяются по лицензии **GNU GPL v3.0 или более поздней**
(GPL-3.0-or-later) — см. [`LICENSE`](LICENSE). Текст GPL v3 взят из
[репозитория Mednonogov/ZX0](https://gitlab.com/Mednonogov/ZX0/-/blob/master/LICENSE),
раздел «How to Apply» адаптирован под проект:
Copyright (C) 2026 Михаил Богданов. Сторонние компоненты сохраняют свои
лицензии; перечень — в [`NOTICE.md`](NOTICE.md).

Оригинальные игры UFO1/UFO2/BR1/BR2(Demo) © 1995–2000 и оригинальный
«Чёрный Ворон» / Black Raven © 1997 принадлежат Vyacheslav «Copperfeet»
Mednonogov (Copperfeet). Название игры и оригинальные игровые материалы
(графика, музыка, карты, тексты) также принадлежат Copperfeet /
Vyacheslav «Copperfeet» Mednonogov; уведомление об этих правах и сторонних
компонентах — в [`NOTICE.md`](NOTICE.md). Проект не является официальным
изданием оригинальной игры.
