@echo off
rem Build RogueVaniaEditor outside the agent sandbox.
rem UBT-spawned cl.exe dies instantly inside the Agent job tree, so this must be
rem launched through Task Scheduler: Start-Detached.ps1 -FilePath <this file>
setlocal
set ENGINE=G:\Epic\EpicApps\UE_5.8
set PROJ=G:\Epic\UnrealProjects\RogueVania\RogueVania.uproject
set OUT=G:\Epic\UnrealProjects\RogueVania\Saved\build_dev.log
if not exist "%~dp0..\Saved" mkdir "%~dp0..\Saved"
call "%ENGINE%\Engine\Build\BatchFiles\Build.bat" RogueVaniaEditor Win64 Development -Project="%PROJ%" -WaitMutex -NoUBA -MaxParallelActions=2 > "%OUT%" 2>&1
echo BUILD_EXIT=%ERRORLEVEL% >> "%OUT%"
endlocal
