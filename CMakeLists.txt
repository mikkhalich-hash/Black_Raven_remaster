cmake_minimum_required(VERSION 3.20)
project(blackraven CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra)

# ---- SDL3 ----
# Путь к конфигурации SDL3 задаётся через -DSDL3_DIR=...
find_package(SDL3 CONFIG REQUIRED)

# путь к рантайм-библиотеке SDL3.dll: SDL3_DIR указывает на lib/cmake/SDL3
if(SDL3_DIR)
  get_filename_component(_sdl_root "${SDL3_DIR}/../../.." ABSOLUTE)
  set(SDL3_DLL "${_sdl_root}/bin/SDL3.dll")
endif()

# ---- ядро: правила и данные, без SDL ----
# map      — чтение .brmap
# tileset  — тайлы ландшафта из .dat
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
  src/core/tileset.cpp
  src/core/sim.cpp
  src/core/sim_move.cpp
  src/core/sim_combat.cpp
  src/core/sim_magic.cpp
  src/core/sim_economy.cpp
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
  src/game/camera.cpp
    src/game/selection.cpp
    src/game/cli_tests.cpp
    src/game/cli_options.cpp
    src/game/headless_runner.cpp
    src/game/level_tests.cpp
    src/game/queue_tests.cpp
    src/game/ai_tests.cpp
    src/game/campaign_smoke.cpp
    src/game/spell_tests.cpp
    src/game/all_tests.cpp
    src/game/save_tests.cpp
    src/game/render_tests.cpp
    src/game/input_tests.cpp
    src/game/core_tests.cpp
    src/game/core_tests_data.cpp
    src/game/core_tests_economy.cpp
    src/game/core_tests_combat.cpp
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
add_executable(braeditor src/editor/main.cpp)
target_link_libraries(braeditor PRIVATE brrender brdata)

# ---- предупреждения = ошибки для остальных целей ----
foreach(tgt brdata brrender blackraven braeditor)
  if(MSVC)
    target_compile_options(${tgt} PRIVATE /W4 /WX)
  else()
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Werror)
  endif()
endforeach()

# ---- SDL3.dll рядом с исполняемыми файлами ----
if(SDL3_DLL AND EXISTS "${SDL3_DLL}")
  foreach(tgt blackraven braeditor)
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
# Проверка ввода, горячих клавиш, миникарты и блокировок HUD.
add_test(NAME input
         COMMAND blackraven --input-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
# Аудит ядра, экономики, боя и сценарных миссий.
add_test(NAME core
         COMMAND blackraven --core-test
         WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(spell validate_data input core PROPERTIES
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
set_tests_properties(ai ai_hold ai_building ai_target PROPERTIES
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
