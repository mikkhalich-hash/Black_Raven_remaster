cmake_minimum_required(VERSION 3.20)
project(blackraven CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ccache рядом с компилятором: ускоряет повторные чистые сборки.
option(BR_USE_CCACHE "Использовать ccache, если найден" ON)
if(BR_USE_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  get_filename_component(_br_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  find_program(BR_CCACHE NAMES ccache ccache.exe HINTS "${_br_compiler_dir}")
  if(BR_CCACHE)
    if(DEFINED ENV{CCACHE_DIR} AND NOT "$ENV{CCACHE_DIR}" STREQUAL "")
      set(CMAKE_CXX_COMPILER_LAUNCHER "${BR_CCACHE}")
    else()
      # Самодостаточный кэш рядом со сборкой, если CCACHE_DIR не задан.
      file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/ccache")
      set(CMAKE_CXX_COMPILER_LAUNCHER
          "${CMAKE_COMMAND}" "-E" "env"
          "CCACHE_DIR=${CMAKE_BINARY_DIR}/ccache" "${BR_CCACHE}")
    endif()
    message(STATUS "ccache: ${BR_CCACHE}")
  endif()
endif()

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra)

# ---- необязательные инструментальные сборки ----
option(BR_COVERAGE "Инструментальное покрытие gcov (--coverage)" OFF)
option(BR_SANITIZE "ASan+UBSan (-fsanitize=address,undefined), GCC/Clang" OFF)
if(BR_COVERAGE AND BR_SANITIZE)
  message(FATAL_ERROR "BR_COVERAGE и BR_SANITIZE нельзя включать вместе")
endif()
if(BR_COVERAGE)
  if(MSVC)
    message(FATAL_ERROR "BR_COVERAGE требует GCC/Clang с gcov")
  endif()
  add_compile_options(--coverage -O0 -g)
  add_link_options(--coverage)
endif()
if(BR_SANITIZE)
  if(MSVC)
    message(FATAL_ERROR "BR_SANITIZE требует GCC/Clang с ASan/UBSan")
  endif()
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
endif()

# ---- SDL3 ----
# Путь к конфигурации SDL3 задаётся через -DSDL3_DIR=...
find_package(SDL3 CONFIG REQUIRED)

# путь к рантайм-библиотеке SDL3.dll: SDL3_DIR указывает на lib/cmake/SDL3
if(SDL3_DIR)
  get_filename_component(_sdl_root "${SDL3_DIR}/../../.." ABSOLUTE)
  set(SDL3_DLL "${_sdl_root}/bin/SDL3.dll")
endif()

# ---- ядро: правила и данные, без SDL ----
# map      — чтение .brmap и сторона тайла (kTileSide)
# terrain  — типы местности и цвета (terrain_data.cpp сгенерирован)
add_library(brcore STATIC
  src/core/assets.cpp
  src/core/file_io.cpp
  src/core/content.cpp
src/core/content_validate.cpp
  src/core/map.cpp
  src/core/mission.cpp
  src/core/effects.cpp
  src/core/sounds.cpp
  src/core/tasks.cpp
  src/core/sim.cpp
  src/core/sim_move.cpp
  src/core/sim_combat.cpp
  src/core/sim_magic.cpp
  src/core/sim_economy.cpp
  src/core/building_access.cpp
  src/core/sim_build.cpp
  src/core/sim_produce.cpp
  src/core/sim_triggers.cpp
  src/core/sim_world.cpp
  src/core/sim_ai.cpp
  src/core/tech.cpp
  src/core/terrain.cpp
  src/core/sprites.cpp
  src/core/corpses.cpp
  src/core/building_frames.cpp
  src/core/tile_rects.cpp
  src/core/tile_animations.cpp
  src/core/unit_menu.cpp
  src/core/building_menu.cpp
  src/core/fog.cpp
  src/core/group.cpp
  src/core/json.cpp
  src/core/units.cpp
  src/core/path.cpp
  src/core/level.cpp
  src/core/level_file.cpp
  src/core/load_util.cpp
  src/core/spells.cpp
  src/core/resources.cpp
  src/core/rules.cpp
)

# ---- слой данных: JSON-уровни и сейвы, без SDL ----
add_library(brdata STATIC
  src/data/level_json.cpp
  src/data/game_content.cpp
  src/data/savegame.cpp
  src/data/savegame_codec.cpp
)
target_link_libraries(brdata PUBLIC brcore)
target_include_directories(brdata PUBLIC src)
target_include_directories(brcore PUBLIC src third_party)

# Все пять целей собираются с -Werror.
# brcore объявлен первым — флаги ставим сразу; brdata/brrender/blackraven/
# braeditor получают те же флаги ниже, в foreach «предупреждения = ошибки
# для остальных целей» (к тому моменту все цели уже объявлены).
if(MSVC)
    target_compile_options(brcore PRIVATE /W4 /WX)
else()
    target_compile_options(brcore PRIVATE -Wall -Wextra -Werror)
endif()

# ---- отрисовка: SDL-зависимая часть, общая для игры и редактора ----
add_library(brrender STATIC
  src/render/camera.cpp
  src/render/atlas.cpp
  src/render/units.cpp
  src/render/corpses.cpp
  src/render/effects.cpp
  src/render/sound.cpp
  src/render/font.cpp
  src/render/audio.cpp
  src/render/scene.cpp
  src/render/screenshot.cpp
)
target_link_libraries(brrender PUBLIC brcore SDL3::SDL3)

# ---- игра ----
add_executable(blackraven src/game/main.cpp
    src/game/menu_demo.cpp
    src/game/keys.cpp
    src/game/build_info.cpp
  src/game/camera.cpp
    src/game/selection.cpp
  src/game/cli_tests.cpp
  src/game/cli_tests_ui.cpp
  src/game/cli_tests_debug.cpp
    src/game/cli_options.cpp
    src/game/headless_runner.cpp
    src/game/level_tests.cpp
    src/game/queue_tests.cpp
    src/game/ai_tests.cpp
    src/game/mission2_regression_tests.cpp
    src/game/restart_tests.cpp
    src/game/campaign_smoke.cpp
    src/game/spell_tests.cpp
    src/game/all_tests.cpp
    src/game/save_tests.cpp
    src/game/render_tests.cpp
    src/game/input_tests.cpp
  src/game/core_tests.cpp
  src/game/core_tests_data.cpp
  src/game/core_tests_economy.cpp
  src/game/core_tests_production.cpp
  src/game/core_tests_combat.cpp
  src/game/core_tests_squad.cpp
  src/game/core_tests_parity.cpp
    src/game/session.cpp
    src/game/session_commands.cpp
    src/game/session_mouse.cpp
    src/game/session_keyboard.cpp
    src/render/world_view.cpp
    src/ui/hud.cpp
    src/ui/hud_commands.cpp
    src/ui/hud_overlays.cpp
    src/ui/hud_minimap.cpp
    src/ui/ui_config.cpp
  src/ui/menu.cpp
  src/ui/intro.cpp
  src/ui/settings.cpp
  src/ui/cursors.cpp
  src/ui/research.cpp
  src/ui/missions.cpp
  src/ui/debug_menu.cpp)
target_link_libraries(blackraven PRIVATE brrender brdata)

# ---- иконка blackraven.exe (Windows) ----
if(WIN32)
  enable_language(RC)
  file(TO_CMAKE_PATH
       "${CMAKE_SOURCE_DIR}/assets/sprites/ui/black_raven-v2.ico"
       BR_ICON_PATH)
  configure_file(src/game/blackraven.rc.in
                 "${CMAKE_BINARY_DIR}/blackraven.rc" @ONLY)
  # windres не сообщает о зависимости .rc от .ico, поэтому пересборка
  # ресурса после замены иконки иначе не запускается.
  set_source_files_properties("${CMAKE_BINARY_DIR}/blackraven.rc"
                              PROPERTIES OBJECT_DEPENDS "${BR_ICON_PATH}")
  target_sources(blackraven PRIVATE "${CMAKE_BINARY_DIR}/blackraven.rc")
endif()

# ---- редактор ----
add_library(imgui STATIC
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/backends/imgui_impl_sdl3.cpp
  third_party/imgui/backends/imgui_impl_sdlrenderer3.cpp)
target_include_directories(imgui PUBLIC
  third_party/imgui third_party/imgui/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3)

add_executable(braeditor
  src/editor/main.cpp
  src/editor/files.cpp
  src/editor/document.cpp
  src/editor/state.cpp
  src/editor/operations.cpp
  src/editor/layout.cpp
  src/editor/help_overlay.cpp
  src/editor/view.cpp
  src/editor/input.cpp
  src/editor/input_key.cpp
  src/editor/input_mouse.cpp
  src/editor/ui_helpers.cpp
  src/editor/ui_shell.cpp
  src/editor/imgui_shell.cpp
  src/editor/imgui_inspector.cpp
  src/editor/imgui_dialogs.cpp
  src/editor/minimap.cpp
  src/editor/selection.cpp
  src/editor/persistence.cpp
  src/editor/autosave.cpp
  src/editor/editor_tests.cpp)
target_link_libraries(braeditor PRIVATE brrender brdata imgui)

add_executable(braresedit
  src/resedit/main.cpp
  src/resedit/palette.cpp
  src/resedit/effects_document.cpp
  src/resedit/corpse_images_document.cpp
  src/resedit/json_text_document.cpp
  src/resedit/spellbook_document.cpp
  src/resedit/tile_document.cpp
  src/resedit/tile_metadata_document.cpp
  src/resedit/unit_sprite_document.cpp
  src/resedit/unit_rules_document.cpp
  src/resedit/resedit_tests.cpp)
target_link_libraries(braresedit PRIVATE brcore imgui)

# ---- предупреждения = ошибки для остальных целей ----
foreach(tgt brdata brrender blackraven braeditor braresedit)
  if(MSVC)
    target_compile_options(${tgt} PRIVATE /W4 /WX)
  else()
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Werror)
  endif()
endforeach()

# ---- SDL3.dll рядом с исполняемыми файлами ----
if(SDL3_DLL AND EXISTS "${SDL3_DLL}")
  foreach(tgt blackraven braeditor braresedit)
    add_custom_command(TARGET ${tgt} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
              "${SDL3_DLL}" $<TARGET_FILE_DIR:${tgt}>)
  endforeach()
endif()

# ---- автономные проверки ----
# Каждая проверка — вызов blackraven с флагом --*-test: код 0 = успех, иначе провал.
# Работают без окна и без звукового устройства (SDL_VIDEODRIVER=dummy).
# Запуск всех:  ctest --test-dir port/build --output-on-failure
# Или без CMake: scripts/test-all.cmd
enable_testing()
set(BR_HEADLESS_FLAGS
  --resources-test
  --level-test
  --queue-test
  --save-test
  --water-test
  --sim-test
  --move-test
  --group-test
  --fight-test
  --area-test
  --answer-test
  --raise-test
  --edge-test
  --approach-test
  --fog-test
  --idle-test
  --tech-test
  --triggers-test
  --groups-test
  --economy-test
  --keys-test
  --build-test
  --hire-test
  --research-test
  --stack-test
  --sound-test
  --menu-test
  --missions-test
  --debug-test
  --limits-test
  --stump-test
  --narrow-harvest-test
  --end-test
  --settings-test
  --research-screen-test
  --music-test
  --golden-loaders
  --primitives-parity
  --terrain-parity
  --tasks-parity
  --content-parity
  --sounds-parity
  --corpses-parity
  --effects-parity
  --unit-menu-parity
  --building-menu-parity
  --manifest-parity)

foreach(flag IN LISTS BR_HEADLESS_FLAGS)
  string(REGEX REPLACE "^--" "" test_name "${flag}")
  string(REGEX REPLACE "-test$" "" test_name "${test_name}")
  add_test(NAME ${test_name} COMMAND blackraven ${flag}
           WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  set_tests_properties(${test_name} PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
endforeach()

# Проверка заклинаний (призывы, ауры, бессмертие, смерч).
add_test(NAME spell
         COMMAND blackraven --spell-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Проверка данных и PNG-атласов (юниты, пленные, эффекты, трупы).
add_test(NAME validate_data
         COMMAND blackraven --validate-data
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# PNG-ассеты после отказа от старых форматов: шрифт, листы тайлов,
# границы tile_rects и отсутствие .fnt/.dat в assets/.
add_test(NAME png_assets
         COMMAND blackraven --png-assets-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Проверка ввода, горячих клавиш, миникарты и блокировок HUD.
add_test(NAME input
         COMMAND blackraven --input-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Аудит ядра, экономики, боя и сценарных миссий.
add_test(NAME core
         COMMAND blackraven --core-test --core-test-shard 0
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(spell validate_data png_assets input core
  PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# ИИ проверяется на настоящем уровне кампании (JSON), а не на .brmap.
add_test(NAME ai COMMAND blackraven --level 3 --campaign human --ai-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ai_hold COMMAND blackraven --level 3 --campaign human --ai-hold-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ai_building COMMAND blackraven --level 3 --campaign human --ai-building-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ai_target COMMAND blackraven --level 3 --campaign human --ai-target-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Техпрофиль ИИ в кампании за кунгов: лимиты всегда берутся из k*-блока.
add_test(NAME ai_limits COMMAND blackraven --level 1 --campaign kung --ai-limits-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Маги ИИ не должны останавливать собственный отход (updateAiMageReactions).
add_test(NAME ai_mage_retreat COMMAND blackraven --level 3 --campaign human --ai-mage-retreat-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Стартовые рабочие ИИ: грузовой тип 1/2/10/11 сбрасывается на 0/9.
add_test(NAME ai_start_workers COMMAND blackraven --level 3 --campaign human --ai-start-workers-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Заклинания магов ИИ: таблица ролей 10..17 (лечение/пояс/дождь/призывы).
add_test(NAME ai_mage_spell COMMAND blackraven --level 3 --campaign human --ai-mage-spell-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Недостижимая цель не должна пересчитывать A* каждый тик (u.timer).
add_test(NAME ai_target_retry COMMAND blackraven --level 3 --campaign human --ai-target-retry-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Мелкие правки ИИ: REpeon (+160 к волне), ZAMENA при levTYP=0, OUTme.
add_test(NAME ai_small_fixes COMMAND blackraven --level 3 --campaign human --ai-small-fixes-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Балансировка агрессивности: приоритет зданий и лимит levTYP == 2.
add_test(NAME ai_aggression COMMAND blackraven --level 3 --campaign human --ai-aggression-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ai_waves_require_producer
         COMMAND blackraven --level 3 --campaign human --ai-waves-require-producer-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Перезапуск миссии: content перезагружается с диска, карта сбрасывается.
add_test(NAME restart_map_reset
         COMMAND blackraven --level 3 --campaign human --restart-map-reset-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Автопоиск нового рудника: радиус 20 и проверка разведанности.
add_test(NAME mine_depleted_radius
         COMMAND blackraven --level 2 --campaign human --mine-depleted-radius-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Четыре регрессии по прохождению миссии 2.
add_test(NAME drop_blocked_loop
         COMMAND blackraven --level 2 --campaign human --drop-blocked-loop-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME building_overlap_tiles
         COMMAND blackraven --level 2 --campaign human --building-overlap-tiles-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ai_guard_mine_watch
         COMMAND blackraven --level 2 --campaign human --ai-guard-mine-watch-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME combat_chokepoint_queue
         COMMAND blackraven --level 2 --campaign human --combat-chokepoint-queue-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME attack_building_align
         COMMAND blackraven --level 2 --campaign human --attack-building-align-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME melee_adjacent_edge
         COMMAND blackraven --level 2 --campaign human --melee-adjacent-edge-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME drop_unreachable_fallback
         COMMAND blackraven --level 2 --campaign human --drop-unreachable-fallback-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME forest_origin_stable
         COMMAND blackraven --level 2 --campaign human --forest-origin-stable-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME ui_building_repair_fixes
         COMMAND blackraven --level 2 --campaign human --ui-building-repair-fixes-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME mine_click_jitter
         COMMAND blackraven --level 2 --campaign human --mine-click-jitter-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME guard_reaction
         COMMAND blackraven --level 2 --campaign human --guard-reaction-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME mage_behavior
         COMMAND blackraven --level 2 --campaign human --mage-behavior-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_test(NAME squad_corridor_attack
         COMMAND blackraven --level 2 --campaign human --squad-corridor-attack-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(ai ai_hold ai_building ai_target ai_limits ai_mage_retreat
  ai_start_workers ai_mage_spell ai_target_retry ai_small_fixes ai_aggression
  restart_map_reset mine_depleted_radius drop_blocked_loop building_overlap_tiles
  ai_guard_mine_watch combat_chokepoint_queue ai_waves_require_producer
  attack_building_align ui_building_repair_fixes mine_click_jitter
  guard_reaction mage_behavior melee_adjacent_edge drop_unreachable_fallback
  forest_origin_stable squad_corridor_attack
  PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# Кампания целиком: каждая миссия грузится заново и крутится без окна.
# Ловит битые уровни, юнитов за границей карты и отрицательные ресурсы
# на всех миссиях, а не только на той, что выбрана в --level.
add_test(NAME campaign_smoke
         COMMAND blackraven --campaign-smoke
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(campaign_smoke PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# Редактор карт: переключение биома (перезагрузка .dat, рамок и цветного атласа).
add_test(NAME editor_cycle_tileset
         COMMAND braeditor --map assets/data/maps/w101_s4.brmap --cycle-tileset --out ${CMAKE_BINARY_DIR}/ctest_biome.brmap --save
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(editor_cycle_tileset PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# Редактор: новая карта (--new) сохраняется и затем читается обратно.
add_test(NAME editor_new_map
         COMMAND ${CMAKE_COMMAND}
                 -DBRAEDITOR=$<TARGET_FILE:braeditor>
                 -DOUT=${CMAKE_BINARY_DIR}/ctest_new_map.brmap
                 -DRELOAD=${CMAKE_BINARY_DIR}/ctest_new_map_reload.brmap
                 -DWORKDIR=${CMAKE_SOURCE_DIR}
                 -P ${CMAKE_SOURCE_DIR}/tests/editor_new_map.cmake)
set_tests_properties(editor_new_map PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# Редактор: доменные проверки истории, валидации и безопасных операций.
add_test(NAME editor_core_selftest
        COMMAND braeditor --editor-test
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(editor_core_selftest PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

add_test(NAME resedit_core_selftest
         COMMAND braresedit --resedit-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(resedit_core_selftest PROPERTIES
  ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

# Медленные тесты: scripts/quick_check.py исключает их по умолчанию.
set_tests_properties(core campaign_smoke PROPERTIES LABELS "slow")
