@echo off
setlocal
cd /d "%~dp0..\.."
python tools\monitoring\server.py --open-browser --reuse-existing
