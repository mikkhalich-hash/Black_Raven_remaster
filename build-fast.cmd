@echo off
chcp 65001 >nul
rem Быстрая сборка: инкрементальная компиляция, полные проверки и ZIP.
rem Запуск из любого каталога: build-fast.cmd
setlocal
cd /d "%~dp0"

python scripts\quick_check.py build --all -j 8
if errorlevel 1 goto :fail

python scripts\package_zip.py --force
if errorlevel 1 goto :fail

echo.
echo Готово: build\blackraven.exe, build\braeditor.exe и release\BlackRaven-beta.zip обновлены.
exit /b 0

:fail
set "BR_RC=%errorlevel%"
echo.
echo Ошибка сборки, тестов или упаковки; код %BR_RC%.
exit /b %BR_RC%
