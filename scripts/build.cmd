@echo off
rem Build Black Raven with portable w64devkit + SDL3.
rem Override: W64DEVKIT_BIN, SDL3_CMAKE, BUILD_DIR.
setlocal
cd /d "%~dp0.."

if not defined W64DEVKIT_BIN set "W64DEVKIT_BIN=D:\src\DeepSeek\_game\toolchain\w64devkit\bin"
if not defined SDL3_CMAKE set "SDL3_CMAKE=D:\src\DeepSeek\_game\toolchain\SDL3-3.4.20\x86_64-w64-mingw32\lib\cmake\SDL3"
if not defined BUILD_DIR set "BUILD_DIR=build"

if not exist "%W64DEVKIT_BIN%\g++.exe" goto no_compiler
if not exist "%SDL3_CMAKE%\SDL3Config.cmake" goto no_sdl

set "PATH=%W64DEVKIT_BIN%;%PATH%"
cmake -S . -B "%BUILD_DIR%" -G "MinGW Makefiles" -DCMAKE_MAKE_PROGRAM="%W64DEVKIT_BIN%\make.exe" -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="%W64DEVKIT_BIN%\gcc.exe" -DCMAKE_CXX_COMPILER="%W64DEVKIT_BIN%\g++.exe" -DSDL3_DIR="%SDL3_CMAKE%"
if errorlevel 1 exit /b 1

cmake --build "%BUILD_DIR%" -j 8
if errorlevel 1 exit /b 1

echo.
echo Done: %BUILD_DIR%\blackraven.exe
exit /b 0

:no_compiler
echo Compiler not found: %W64DEVKIT_BIN%\g++.exe
echo Set W64DEVKIT_BIN.
exit /b 1

:no_sdl
echo SDL3 not found: %SDL3_CMAKE%\SDL3Config.cmake
echo Set SDL3_CMAKE.
exit /b 1
