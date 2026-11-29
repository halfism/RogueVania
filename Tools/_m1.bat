@echo off
rem M1 acceptance probe: movement feel. Drives the movement component with
rem simulated input at a fixed 1/120 step, so results do not depend on fps.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvm1probe -abslog="%ROOT%\Saved\m1probe.log"
echo M1PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\m1probe.log"
endlocal
