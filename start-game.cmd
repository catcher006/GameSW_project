@echo off
setlocal
cd /d "%~dp0SimpleGame"
if not exist "..\Release\SimpleGame.exe" (
    echo Build the Release configuration in Visual Studio first.
    pause
    exit /b 1
)
"..\Release\SimpleGame.exe" %*
