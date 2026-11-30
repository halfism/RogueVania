@echo off
rem M2 acceptance probe: weapon state machine + hit detection, fixed 1/120 step.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvm2probe -abslog="%ROOT%\Saved\m2probe.log"
echo M2PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\m2probe.log"
endlocal
