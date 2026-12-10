@echo off
rem B7 acceptance probe: chest / shop / portal + props showcase shot.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvb7probe -NoZen -unattended -abslog="%ROOT%\Saved\b7probe.log"
echo B7PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\b7probe.log"
endlocal
