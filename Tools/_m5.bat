@echo off
rem M5 acceptance probe: cells / pickup / death / unlock / save.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvm5probe -NoZen -unattended -abslog="%ROOT%\Saved\m5probe.log"
echo M5PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\m5probe.log"
endlocal
