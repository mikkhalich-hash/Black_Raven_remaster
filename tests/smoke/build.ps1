#Requires -Version 5.1
<#
    Сборка проверочного примера SDL3.

    Скрипт сам находит toolchain (w64devkit + SDL3) вверх по дереву каталогов,
    поэтому не зависит от того, как распаковался архив (winlibs кладёт mingw64/,
    SDL3 — свой каталог с версией в имени).

    .\build.ps1
    .\build.ps1 -Run     # собрать, запустить и проверить кадр
#>
param(
    [switch]$Run
)

$ErrorActionPreference = 'Stop'

$here = $PSScriptRoot

# --- корень репозитория: первый каталог вверх, где есть toolchain/ ---
$root = $here
while ($root -and -not (Test-Path (Join-Path $root 'toolchain'))) {
    $parent = Split-Path $root -Parent
    if (-not $parent -or $parent -eq $root) { break }
    $root = $parent
}
$toolchain = Join-Path $root 'toolchain'
if (-not (Test-Path $toolchain)) {
    Write-Host "toolchain not found above $here (см. docs/build/ENVIRONMENT.md)" -ForegroundColor Red
    exit 1
}

$src = Join-Path $here 'sdl_smoke.cpp'
$exe = Join-Path $here 'smoke.exe'

if (-not (Test-Path $src)) { Write-Host "missing: $src" -ForegroundColor Red; exit 1 }

# --- компилятор ---
$gxx = Get-ChildItem $toolchain -Recurse -Filter 'g++.exe' -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\bin\\g\+\+\.exe$' } |
        Select-Object -First 1
if (-not $gxx) { Write-Host "g++.exe not found under $toolchain" -ForegroundColor Red; exit 1 }
$mingwRoot = Split-Path (Split-Path $gxx.FullName -Parent) -Parent

# --- SDL3: каталог, где лежит SDL3\SDL.h (только x86_64, не i686) ---
$sdlHdr = Get-ChildItem $toolchain -Recurse -Filter 'SDL.h' -ErrorAction SilentlyContinue |
          Where-Object { $_.DirectoryName -match 'SDL3$' -and $_.FullName -notmatch 'i686' } |
          Select-Object -First 1
if (-not $sdlHdr) { Write-Host "SDL3 headers not found under $toolchain" -ForegroundColor Red; exit 1 }
$sdlInc = Split-Path $sdlHdr.DirectoryName -Parent
$sdlPrefix = Split-Path $sdlInc -Parent

$libDirs = @(
    (Join-Path $sdlPrefix 'lib\x86_64-w64-mingw32'),
    (Join-Path $sdlPrefix 'lib'),
    (Join-Path $sdlPrefix 'lib64')
) | Where-Object { Test-Path $_ }

if (-not $libDirs) { Write-Host "SDL3 lib dir not found under $sdlPrefix" -ForegroundColor Red; exit 1 }

Write-Host "g++:    $($gxx.FullName)"
Write-Host "sdl3:   $sdlPrefix"

$args = @('-std=c++20', '-O2', '-Wall', '-Wextra', $src, "-I$sdlInc")
foreach ($d in $libDirs) { $args += "-L$d" }
$args += @('-lSDL3', '-o', $exe)

& $gxx.FullName @args
if ($LASTEXITCODE -ne 0) { Write-Host "compile failed" -ForegroundColor Red; exit 1 }

# --- DLL рядом с exe ---
$dll = Get-ChildItem $sdlPrefix -Recurse -Filter 'SDL3.dll' -ErrorAction SilentlyContinue |
       Select-Object -First 1
if ($dll) {
    Copy-Item $dll.FullName (Join-Path $here 'SDL3.dll') -Force
    Write-Host "dll:    $($dll.FullName)"
}

Write-Host "built: $exe" -ForegroundColor Green
Write-Host "g++ version: $((& $gxx.FullName --version | Select-Object -First 1))"

if ($Run) {
    Push-Location $here
    try {
        $env:SDL_VIDEODRIVER = 'dummy'
        $env:SDL_AUDIODRIVER = 'dummy'
        & $exe
        Write-Host "exit code: $LASTEXITCODE"
    } finally {
        Pop-Location
    }
}
