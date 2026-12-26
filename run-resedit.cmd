@echo off
chcp 65001 >nul
rem Запуск редактора ресурсов braresedit. Переходит в свой каталог, чтобы нашлись assets\.
rem Примеры:
rem   run-resedit.cmd
rem   run-resedit.cmd --section 2 --unit 0
rem   run-resedit.cmd --section 3 --unit 0
setlocal
cd /d "%~dp0"

if not exist "build\braresedit.exe" (
    echo Не найден build\braresedit.exe
    echo Соберите проект: python scripts\configure.py, затем cmake --build build
    exit /b 1
)

if "%~1"=="" (
    "build\braresedit.exe"
) else (
    "build\braresedit.exe" %*
)
exit /b %ERRORLEVEL%
