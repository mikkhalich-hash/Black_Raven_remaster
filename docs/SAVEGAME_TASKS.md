# Задание: стадия 3 — savegame на tl::expected + точные field

> **Выполнено; историческая запись.** Сейвы v2 с CRC32 и совместимостью —
> см. [`BETA_STATUS.md`](BETA_STATUS.md).

Статус: выполняется.

## Цель

1. `saveGame`, `loadGame`, `quickSaveRotate`, `quickLoadLatest` →
   `tl::expected<..., LoadError>`; `[[nodiscard]]`.
2. Атомарная загрузка: при ошибке `state`/`content` не меняются.
3. Обновить всех вызывающих (main/session_commands/headless/tests).
4. Точные `LoadError.field`: units, mission, tileRects, buildingFrames,
   rules, map.
5. Тесты: round-trip, CRC, format, NotFound/ParseError/IoError,
   быстрые слоты, golden field.
6. docs/ERRORS.md, ci_check.py, теги `savegame-typed`, `fields-precise`,
   `stage3-complete`.

## Дизайн

- `expected<void, LoadError> saveGame(...)`; `expected<void, LoadError>
  loadGame(...)` (out-параметры сохраняются).
- `expected<std::string, LoadError> quickSaveRotate/quickLoadLatest`
  (путь слота).
- `listSaveSlots` остаётся `vector<SaveSlotInfo>` (терпит битые слоты).
- Коды: NotFound/IoError/ParseError/InvalidData/Unsupported; path —
  файл сейва; category пуст.
- Формат `blackraven.save/1` не меняется.

## Порядок

A. Инвентаризация return'ов savegame.cpp.
B. saveGame typed.
C. loadGame typed + атомарность.
D. quick-слоты + вызывающие.
E. Точные field + golden.
F. docs/CI/теги.

## DoD

- Ни один save/load не игнорируется; `-Werror` зелёный.
- loadGame при ошибке не портит состояние.
- ctest ≥56, ci_check exit 0, save/load smoke.

Статус: выполнено. Теги `savegame-typed`, `fields-precise`, `stage3-complete`.
