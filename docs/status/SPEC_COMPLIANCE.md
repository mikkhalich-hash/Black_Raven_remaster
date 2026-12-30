# Соответствие ТЗ (DEVELOPMENT_SPEC-v4)

Статусы: ✅ выполнено, 🟡 частично, ⬜ не начато.
Актуально на 2026-12-27 (бета); сводка — `BETA_STATUS.md`.

## Модули

| № | Требование | Статус | Где |
|---|---|---|---|
| 1.1 | Пулы сущностей 48/48/6, 72 здания, 24 снаряда | 🟡 | юниты/здания в векторах, лимиты 48/6 проверяются при найме; жёсткие пулы не навязаны |
| 1.2 | Таблицы баланса из спецификации | ✅ | `assets/data/*.json` (units, buildings, tech, spells, resources) |
| 1.3 | Загрузчик 32 уровней, `MASTER`, `LEV_T` | ✅ | `data/level_json.cpp`, `--level-test` |
| 2.1 | Порядок тика | 🟡 | принято как архитектурное отклонение (решение 2026-12-27): свой фиксированный порядок, близкий к ТЗ; см. `docs/architecture/ARCHITECTURE.md` |
| 2.2 | FSM `MOVZZ` 29 состояний | 🟡 | принято как архитектурное отклонение (решение 2026-12-27): эквивалентные состояния Move/Attack/Harvest/Build/Raise/Repair/Dead |
| 3.1 | Скорости 1..4 px/тик, диагонали | ✅ | `core/sim_move.cpp` |
| 3.2 | Поиск пути с лимитами и прозрачностью | 🟡 | принято как архитектурное отклонение (решение 2026-12-27): A* + fallback, оригинальный `GO_MAN/MAKE_R` не внедряется |
| 3.3 | Туман войны, `y |= 0x80` | ✅ | `core/fog.*`, `updateFog` |
| 4.1 | Шахты/лес, 100 за ходку, истощение | ✅ | `core/sim_economy.cpp`, `core/building_access.cpp` (доступ к периметру и ожидание) |
| 4.2 | Стройка, лимиты, еда, ремонт | ✅ | стройка/еда/лимиты/ремонт есть; ремонт подключён к UI (`ui_building_repair_fixes`) |
| 4.3 | Апгрейды `cTIC` | ✅ | `requestResearch`, `effective*`; `cARC` раздельно для людей и кунгов: урон, дальность атаки, `scan` (0/1/2) |
| 5.1 | Ближний/дальний бой, каденции | ✅ | `core/sim_combat.cpp` |
| 5.2 | Пул снарядов, урон по площади | ✅ | `SimState::effects`, `hitArea` |
| 5.3 | 12 заклинаний | ✅ | `core/sim_magic.cpp`, `spells.json`, `--spell-test` |
| 6.1 | `kINTEL`, волны, роли | 🟡 | волны, роли, охрана, `HELPme`/`ZAMENA`/`OUTme`, маршрут к цели; P4.1 (платная экономика ИИ) закрыт 2026-12-13; P1.1/P5.1/P5.2 сняты с реализации — реализовывать не будем (решение 2026-12-27), см. `AI_FIX_PLAN_STATUS.md` |
| 6.2 | Скрипты миссий 1/113/114/208, подземелья | ✅ | миссия 1, выход из пещер, стандарт; спецтриггеры 113/114/208 активируются из реальных JSON-миссий (`wave_activation`, `boss_patch`, `timed_assault`) |
| 7.1 | Цветные тайлы/спрайты, здания, эффекты | ✅ | `render/*`, атласы 4 биомов; вода 113..127 с правильным сдвигом кадров |
| 7.2 | HUD, кнопки, цены | ✅ | `ui/hud.cpp` |
| 7.3 | 9 SFX + 10+ треков | ✅ | `render/audio.*`, 16 треков |
| 7.4 | Сейв JSON + CRC32 | ✅ | `data/savegame.*`, `F5/F6`, `--save-test` |

## Раздел 4: современные PC-механики

| Пункт | Статус | Детали |
|---|---|---|
| 4.1 Камера WASD/стрелки/край/MMB/зум | ✅ | `game/camera.cpp`, `ui.json` → `camera` |
| 4.2 Группы `Ctrl+1..0`, бейдж на спрайте | ✅ | `game/selection.cpp`, `render/world_view.cpp` |
| 4.3 Очередь найма `+1/+5`, отмена, счётчик | ✅ | `sim_produce.cpp`, `hud.cpp`, `--queue-test` |
| 4.4 Миникарта с раскладкой из JSON | ✅ | `ui/hud_minimap.*`, `MinimapLayoutConfig` |

## Этапы

| Этап | Статус | Критерий |
|---|---|---|
| 1. Фундамент и данные | ✅ | все 32 уровня загружаются и сверяются с `.brmap` |
| 2. Карта, камера, движение, туман | ✅ | юниты ходят, туман раскрывается, стены обходятся |
| 3. Экономика, стройка, очередь | ✅ | база строится с нуля, найм очередями |
| 4. Бой, группы, магия | ✅ | сражения, 12 заклинаний, бейджи групп |
| 5. ИИ и кампания | ✅ | 32 миссии и условия победы; ИИ P1.2–P5 и P1.2a; спецтриггеры 113/114/208 работают из реальных JSON-миссий |
| 6. UI, звук, сейвы | ✅ | миникарта, музыка, JSON-сейвы с CRC |

## Проверки

84 тест `ctest`, включая `level` (32 уровня), `ai`/`ai_hold`/`ai_target`/
`ai_building`/`ai_limits`/`ai_mage_retreat`/`ai_start_workers`/`ai_mage_spell`/
`ai_target_retry`/`ai_small_fixes`/`ai_aggression`,
`ai_waves_require_producer`, `restart_map_reset`,
`mine_depleted_radius`, `drop_blocked_loop`, `building_overlap_tiles`,
`ai_guard_mine_watch`, `combat_chokepoint_queue`, `attack_building_align`,
`melee_adjacent_edge`, `drop_unreachable_fallback`, `forest_origin_stable`,
`squad_corridor_attack`,
`ui_building_repair_fixes`, `mine_click_jitter`, `guard_reaction`,
`mage_behavior`, `png_assets` (PNG-шрифт и
тайлы, отсутствие старых `.fnt`/`.dat`), `campaign_smoke` (32 миссии),
`editor_cycle_tileset`, `editor_new_map`, `editor_core_selftest`,
`resedit_core_selftest`, `water`, `input`, `queue`, `spells`, `save`, `sim`,
`core` (база: лимит авто-преследования, «Охранять», автопомощь крестьян,
максимумы исследований). Групповые приказы и ограниченный обход проверяет
`squad_corridor_attack`; сценарии строя удалены 2026-12-16.
Полный прогон ~35 с на Release, 16 потоков (2026-12-16).
