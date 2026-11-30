@echo off
setlocal
cd /d "%~dp0"
python hunted\play.py
if errorlevel 1 pause
