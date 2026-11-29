@echo off
rem M0 acceptance probe: 480x270 capture at 4uu/px, nearest upscale, pixel-count assertions.
rem Reads back the RT and checks 200uu/400uu/100uu boxes render as 50/100/25 px.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -game -windowed -resx=1920 -resy=1080 -rvprobe -abslog="%ROOT%\Saved\probe.log"
echo PROBE_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\probe.log"
endlocal
