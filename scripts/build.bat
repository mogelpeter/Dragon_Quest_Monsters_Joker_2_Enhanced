@echo off
rem Lifts the programs in %EXTRACTED% (from ndsx) to C and compiles them into %BUILD%. No program to start yet: the window is missing. Needs cargo + clang.
cd /d "%~dp0.."
if "%EXTRACTED%"=="" set EXTRACTED=extracted
if "%BUILD%"=="" set BUILD=build
set R=%CD%
cargo build --release -p armlift || exit /b 1
if not exist %EXTRACTED%\arm9.bin ( echo run ndsx first & exit /b 1 )
set L=%R%\target\release\armlift.exe
set SEEDS=tools\armlift\seeds.txt
"%L%" arm9 %EXTRACTED% %BUILD%\gen %SEEDS% || exit /b 1
"%L%" arm7 %EXTRACTED% %BUILD%\gen7 %SEEDS% || exit /b 1
for %%D in (obj9 obj7 objc) do if exist %BUILD%\%%D del /q %BUILD%\%%D\*.o
"%L%" cc %BUILD%\obj9 -O1 -w -I src\core -I %BUILD%\gen src\core\arm9.c src\core\interp.c %BUILD%\gen\*.c || exit /b 1
"%L%" cc %BUILD%\obj7 -O1 -w -DCPU7 -I src\core -I %BUILD%\gen7 src\core\arm7.c src\core\interp.c %BUILD%\gen7\*.c || exit /b 1
"%L%" cc %BUILD%\objc -O2 -w -I src\core src\core\cpu.c src\core\machine.c src\core\render.c src\core\gx.c src\core\audio.c || exit /b 1
echo objects built in %BUILD%
