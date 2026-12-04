@echo off
rem B2 art shots: weapon showcase (windup/active/recovery + greatsword/bow/shield + mirrored facing).
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvarms -NoZen -abslog="%ROOT%\Saved\arms.log"
echo ARMS_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\arms.log"
endlocal
