@echo off
rem One check after every change: build, engine and simulation tests, screenshots of hello and the game.
rem   tools\check.bat           (from anywhere; screenshots go to build\check\)
rem Exit code 0 when everything passed.
setlocal
cd /d "%~dp0.."
set "PATH=D:\Developing\Compilers\mingw64\bin;%PATH%"
set "OUT=build\check"
if not exist "%OUT%" mkdir "%OUT%"
del /q "%OUT%\*.png" 2>nul

echo === build
cmake --build build || goto :fail

echo === engine_test
build\engine_test.exe || goto :fail

echo === sim_test
build\sim_test.exe > "%OUT%\sim_test.log" || (type "%OUT%\sim_test.log" & goto :fail)
echo sim_test passed

echo === hello
build\examples\hello\hello.exe --shot "%OUT%\hello.png" > "%OUT%\hello.log" 2>&1 || goto :fail
if not exist "%OUT%\hello.png" goto :fail

echo === game (seed 7)
build\PixelRealm.exe --seed 7 --shot "%OUT%\game.png" --shot-time 0.4 > "%OUT%\game.log" 2>&1 || goto :fail
if not exist "%OUT%\game.png" goto :fail
build\PixelRealm.exe --title --creator --creator-seed 3 --shot "%OUT%\creator.png" --shot-ui --shot-at 1.5 > "%OUT%\creator.log" 2>&1 || goto :fail
if not exist "%OUT%\creator.png" goto :fail

echo === all checks passed, screenshots in %OUT%\
exit /b 0

:fail
echo === CHECK FAILED
exit /b 1
