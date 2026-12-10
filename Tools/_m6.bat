@echo off
REM M6 probe: room types + shaft branch + one-way platforms
cd /d "%~dp0.."
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
"%EDITOR%" "%CD%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvm6probe -NoZen -unattended "-abslog=%CD%\Saved\m6probe.log"
