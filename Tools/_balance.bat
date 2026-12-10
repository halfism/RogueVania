@echo off
rem B7 pre-check: run 3 full runs, measure cell income vs unlock prices.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvbalance -NoZen -unattended -abslog="%ROOT%\Saved\balance.log"
echo BALANCE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\balance.log"
endlocal
