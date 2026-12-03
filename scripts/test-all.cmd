@echo off
rem All headless checks (no window, no audio device).
setlocal
cd /d "%~dp0.."
if not defined W64DEVKIT_BIN set "W64DEVKIT_BIN=D:\src\DeepSeek\_game\toolchain\w64devkit\bin"
if not defined BUILD_DIR set "BUILD_DIR=build"
set "PATH=%W64DEVKIT_BIN%;%PATH%"
set "SDL_VIDEODRIVER=dummy"
set "SDL_AUDIODRIVER=dummy"
ctest --test-dir "%BUILD_DIR%" -j 4 --output-on-failure
exit /b %ERRORLEVEL%
