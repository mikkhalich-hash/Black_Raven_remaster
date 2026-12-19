@echo off
chcp 65001 >nul
rem Запуск редактора карт. Переходит в свой каталог, чтобы нашлись assets\.
rem Примеры:
rem   run-editor.cmd
rem   run-editor.cmd --map assets/data/maps/w102_s4.brmap --zoom 3
setlocal
cd /d "%~dp0"

if not exist "build\braeditor.exe" (
    echo Не найден build\braeditor.exe
    echo Соберите проект: python scripts\configure.py, затем cmake --build build
    exit /b 1
)

if "%~1"=="" (
    "build\braeditor.exe" --map "assets/data/maps/w101_s4.brmap"
) else (
    "build\braeditor.exe" %*
)
exit /b %ERRORLEVEL%
