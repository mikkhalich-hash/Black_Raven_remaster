@echo off
chcp 65001 >nul
set "SRC=%~1"
if "%SRC%"=="" set "SRC=."
set "DST=%~2"
if "%DST%"=="" set "DST=%~dp0merged_out"
set "MAX_BYTES=319000"

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0merge_split.ps1" -TargetDir "%SRC%" -OutputDir "%DST%" -MaxChunkBytes %MAX_BYTES%
pause
