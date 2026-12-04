@echo off
rem B4 art shots: enemy archetype lineup (idle / windup / active + projectile).
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvmenagerie -NoZen -abslog="%ROOT%\Saved\menagerie.log"
echo MENAGERIE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\menagerie.log"
endlocal
