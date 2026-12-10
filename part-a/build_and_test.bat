@echo off
chcp 65001 >nul
cd /d "%~dp0"
if not exist build mkdir build

rem Put ucrt64 first: MinGW's 32-bit DLLs break the 64-bit cc1.exe
set PATH=C:\msys64\ucrt64\bin;%PATH%

echo [1/3] compiling ...
gcc -std=c11 -Wall -Wextra -O2 -Isrc src\document.c tests\test_document.c -o build\test_document.exe
if errorlevel 1 goto :fail
gcc -std=c11 -Wall -Wextra -O2 -Isrc src\document.c tools\demo_stats.c -o build\demo_stats.exe
if errorlevel 1 goto :fail
gcc -std=c11 -Wall -Wextra -O2 -Isrc src\document.c tools\bench_load.c -o build\bench_load.exe
if errorlevel 1 goto :fail

echo [2/3] running unit tests ...
echo.
build\test_document.exe

echo.
echo [3/3] sample statistics ...
build\demo_stats.exe data\corpus_manifest.txt data\corpus
goto :end

:fail
echo.
echo BUILD FAILED - check that gcc is on PATH

:end
echo.
echo ---- done ----
pause
