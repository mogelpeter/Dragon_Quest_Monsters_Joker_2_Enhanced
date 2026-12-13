@echo off
rem Lifts the programs in %EXTRACTED% (from ndsx) to C and compiles them into %BUILD%. No program to start yet: the runtime is missing. Needs cargo + clang.
cd /d "%~dp0.."
if "%EXTRACTED%"=="" set EXTRACTED=extracted
if "%BUILD%"=="" set BUILD=build
set R=%CD%
cargo build --release -p armlift || exit /b 1
if not exist %EXTRACTED%\arm9.bin ( echo run ndsx first & exit /b 1 )
target\release\armlift.exe arm9 %EXTRACTED% %BUILD%\gen || exit /b 1
target\release\armlift.exe arm7 %EXTRACTED% %BUILD%\gen7 || exit /b 1
if not exist %BUILD%\obj9 mkdir %BUILD%\obj9
if not exist %BUILD%\obj7 mkdir %BUILD%\obj7
del /q %BUILD%\obj9\*.o %BUILD%\obj7\*.o 2>nul
pushd %BUILD%\obj9 && clang -O1 -w -c -I %R%\src\core -I ..\gen ..\gen\*.c || exit /b 1
popd
pushd %BUILD%\obj7 && clang -O1 -w -c -DCPU7 -I %R%\src\core -I ..\gen7 ..\gen7\*.c || exit /b 1
popd
echo lifted code compiled in %BUILD%
