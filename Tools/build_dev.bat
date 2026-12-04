@echo off
rem Build RogueVaniaEditor outside the agent sandbox.
rem
rem 2026-12-04: this machine's UBA detour layer is broken - cl.exe / link.exe
rem randomly exit with code 5 (access denied) with no diagnostics, while running
rem the very same .rsp by hand works fine. "-UBANoDetour + serial actions" is the
rem only combination that builds reliably here.
setlocal
set ENGINE=G:\Epic\EpicApps\UE_5.8
set PROJ=G:\Epic\UnrealProjects\RogueVania\RogueVania.uproject
set OUT=G:\Epic\UnrealProjects\RogueVania\Saved\build_dev.log
if not exist "%~dp0..\Saved" mkdir "%~dp0..\Saved"
call "%ENGINE%\Engine\Build\BatchFiles\Build.bat" RogueVaniaEditor Win64 Development -Project="%PROJ%" -WaitMutex -NoUBA -UBANoDetour -MaxParallelActions=1 > "%OUT%" 2>&1
echo BUILD_EXIT=%ERRORLEVEL% >> "%OUT%"
endlocal
