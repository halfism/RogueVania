@echo off
rem Create M0 assets (M_RVFlat unlit tint material). Headless commandlet.
setlocal
set EDITOR=G:\Epic\EpicApps\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe
set ROOT=G:\Epic\UnrealProjects\RogueVania
"%EDITOR%" "%ROOT%\RogueVania.uproject" -run=pythonscript -script="%ROOT%\Tools\make_assets.py" -nullrhi -nosplash -nop4 -stdout -abslog="%ROOT%\Saved\assets.log"
echo ASSETS_EXIT=%ERRORLEVEL% >> "%ROOT%\Saved\assets.log"
endlocal
