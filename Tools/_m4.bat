@echo off
rem M4 acceptance probe: enemy AI states + damage flow.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvm4probe -NoZen -abslog="%ROOT%\Saved\m4probe.log"
echo M4PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\m4probe.log"
endlocal
