@echo off
chcp 65001 >nul
rem Запуск игры. Переходит в свой каталог, чтобы нашлись assets\.
rem Примеры:
rem   run-game.cmd                       — кампания, миссия 1 (люди)
rem   run-game.cmd --level 5            — подземелье, миссия 5
rem   run-game.cmd --campaign kung --level 1
rem   run-game.cmd --map assets/data/maps/w105_s3.brmap --zoom 2
rem   run-game.cmd --level 3 --shot build\shot.bmp
setlocal
cd /d "%~dp0"

if not exist "build\blackraven.exe" (
    echo Не найден build\blackraven.exe
    echo Соберите проект: python scripts\configure.py, затем cmake --build build
    exit /b 1
)

if "%~1"=="" (
    "build\blackraven.exe" --level 1
) else (
    "build\blackraven.exe" %*
)
exit /b %ERRORLEVEL%
