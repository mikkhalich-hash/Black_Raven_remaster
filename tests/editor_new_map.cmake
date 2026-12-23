# editor_new_map.cmake — headless-проверка --new редактора.
#
# 1. braeditor --new --out FILE --save создаёт карту 64x64.
# 2. Проверяются сигнатура BRMP и минимальный размер файла.
# 3. Созданная карта читается редактором обратно (--map) и сохраняется.

foreach(var BRAEDITOR OUT RELOAD WORKDIR)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "не задана переменная ${var}")
    endif()
endforeach()

file(REMOVE "${OUT}" "${RELOAD}")

execute_process(
    COMMAND "${BRAEDITOR}" --new --out "${OUT}" --save
    WORKING_DIRECTORY "${WORKDIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out1
    ERROR_VARIABLE err1)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "редактор --new завершился с кодом ${rc}:\n${out1}${err1}")
endif()
if(NOT EXISTS "${OUT}")
    message(FATAL_ERROR "файл новой карты не создан: ${OUT}")
endif()

# HEX соответствует ASCII "BRMP".
file(READ "${OUT}" magic LIMIT 4 HEX)
if(NOT magic STREQUAL "42524d50")
    message(FATAL_ERROR "неверная сигнатура новой карты: ${magic}")
endif()
file(SIZE "${OUT}" size)
if(size LESS 8000)
    message(FATAL_ERROR "новая карта подозрительно мала: ${size} байт")
endif()
file(READ "${OUT}" header LIMIT 12 HEX)
if(NOT header MATCHES "^42524d5004004000400010")
    message(FATAL_ERROR "новая карта не 64x64 v4: заголовок ${header}")
endif()

execute_process(
    COMMAND "${BRAEDITOR}" --map "${OUT}" --paint 10,10,61
            --out "${RELOAD}" --save
    WORKING_DIRECTORY "${WORKDIR}"
    RESULT_VARIABLE rc2
    OUTPUT_VARIABLE out2
    ERROR_VARIABLE err2)
if(NOT rc2 EQUAL 0)
    message(FATAL_ERROR "чтение новой карты не удалось, код ${rc2}:\n${out2}${err2}")
endif()
if(NOT EXISTS "${RELOAD}")
    message(FATAL_ERROR "пересохранённая карта не создана: ${RELOAD}")
endif()

# Неверная операция не должна сохранять частичный результат и обязана
# завершиться ненулевым кодом.
set(BAD "${RELOAD}.bad.brmap")
file(REMOVE "${BAD}")
execute_process(
    COMMAND "${BRAEDITOR}" --map "${OUT}" --paint 999,999,1
            --out "${BAD}" --save
    WORKING_DIRECTORY "${WORKDIR}"
    RESULT_VARIABLE rc3
    OUTPUT_VARIABLE out3
    ERROR_VARIABLE err3)
if(rc3 EQUAL 0)
    message(FATAL_ERROR "неверный --paint принят как успех:\n${out3}${err3}")
endif()
if(EXISTS "${BAD}")
    message(FATAL_ERROR "после ошибки всё же создан ${BAD}")
endif()

# --resize — пакетная операция: должна сохранить карту и завершиться сама.
set(RESIZED "${RELOAD}.resized.brmap")
execute_process(
    COMMAND "${BRAEDITOR}" --map "${OUT}" --resize 72,68
            --out "${RESIZED}" --save
    WORKING_DIRECTORY "${WORKDIR}"
    TIMEOUT 20
    RESULT_VARIABLE rc4
    OUTPUT_VARIABLE out4
    ERROR_VARIABLE err4)
if(NOT rc4 EQUAL 0)
    message(FATAL_ERROR "редактор --resize завершился с кодом ${rc4}:\n${out4}${err4}")
endif()
file(READ "${RESIZED}" resized_header LIMIT 12 HEX)
if(NOT resized_header MATCHES "^42524d50040048004400")
    message(FATAL_ERROR "после --resize 72,68 неверный заголовок: ${resized_header}")
endif()

message(STATUS "editor new map: ok (${size} байт)")
