@echo off
rem M3 acceptance probe: procedural level generation invariants.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvm3probe -abslog="%ROOT%\Saved\m3probe.log"
echo M3PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\m3probe.log"
endlocal
