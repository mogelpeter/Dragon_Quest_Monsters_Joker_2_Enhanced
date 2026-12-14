@echo off
rem Lifts the programs in %EXTRACTED% (from ndsx) to C and compiles them into %BUILD%. With the SDL3 VC dev package also builds %BUILD%\dqm.exe (SDL3_DIR, contains include\ and lib\x64\). Needs cargo + clang.
cd /d "%~dp0.."
if "%EXTRACTED%"=="" set EXTRACTED=extracted
if "%BUILD%"=="" set BUILD=build
set R=%CD%
cargo build --release -p armlift -p dqmpack || exit /b 1
if not exist %BUILD% mkdir %BUILD%
copy /y target\release\dqmpack.exe %BUILD%\ >nul
if not exist %EXTRACTED%\arm9.bin ( echo run ndsx first & exit /b 1 )
set L=%R%\target\release\armlift.exe
set SEEDS=tools\armlift\seeds.txt
"%L%" arm9 %EXTRACTED% %BUILD%\gen %SEEDS% || exit /b 1
"%L%" arm7 %EXTRACTED% %BUILD%\gen7 %SEEDS% || exit /b 1
for %%D in (obj9 obj7 objc) do if exist %BUILD%\%%D del /q %BUILD%\%%D\*.o
"%L%" cc %BUILD%\obj9 -O1 -w -I src\core -I %BUILD%\gen src\core\arm9.c src\core\interp.c %BUILD%\gen\*.c || exit /b 1
"%L%" cc %BUILD%\obj7 -O1 -w -DCPU7 -I src\core -I %BUILD%\gen7 src\core\arm7.c src\core\interp.c %BUILD%\gen7\*.c || exit /b 1
"%L%" cc %BUILD%\objc -O2 -w -I src\core src\core\cpu.c src\core\machine.c src\core\render.c src\core\gx.c src\core\audio.c src\core\snapshot.c src\core\mods.c src\core\text.c || exit /b 1
echo objects built in %BUILD%
if "%SDL3_DIR%"=="" set SDL3_DIR=%R%\deps\sdl3\SDL3-3.4.22
if not exist "%SDL3_DIR%\include\SDL3\SDL.h" set SDL3_DIR=%USERPROFILE%\source\SDL3\SDL3-3.4.22
if not exist "%SDL3_DIR%\include\SDL3\SDL.h" ( echo SDL3_DIR not found, skipping dqm.exe & exit /b 0 )
if not exist %BUILD%\objf mkdir %BUILD%\objf
for %%F in (front settings menu panel controls_panel backups_panel cheats cheats_db cheats_panel snap_panel report bugreport update mods_panel ui uitext) do clang -O1 -w -c -I src\core -I src\app -I "%SDL3_DIR%\include" src\app\%%F.c -o %BUILD%\objf\%%F.o || exit /b 1
rem the game's DS title icon, written by ndsx, becomes the program's icon
set RES=
if exist %EXTRACTED%\icon.ico (
  copy /y %EXTRACTED%\icon.ico %BUILD%\icon.ico >nul
  > %BUILD%\app.rc echo 1 ICON "icon.ico"
  pushd %BUILD% && llvm-rc /FO app.res app.rc && popd && set RES=%BUILD%\app.res
)
clang -Xlinker /SUBSYSTEM:WINDOWS -Xlinker /ENTRY:mainCRTStartup %BUILD%\obj9\*.o %BUILD%\obj7\*.o %BUILD%\objc\*.o %BUILD%\objf\*.o %RES% -L "%SDL3_DIR%\lib\x64" -lSDL3 -luser32 -lgdi32 -ldwmapi -lshell32 -lcomdlg32 -lwinhttp -o %BUILD%\dqm.exe || exit /b 1
copy /y "%SDL3_DIR%\lib\x64\SDL3.dll" %BUILD%\ >nul
echo built %BUILD%\dqm.exe
