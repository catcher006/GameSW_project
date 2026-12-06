@echo off
setlocal
rem Arguments are the asset root, build intermediates directory and package directory.
if not exist "%~2" mkdir "%~2"
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /utf-8 /EHsc /O2 "%~dp0bake_background_materials.cpp" /Fo"%~2\BackgroundMaterialBaker.obj" /Fe"%~2\BackgroundMaterialBaker.exe"
if errorlevel 1 exit /b 1
"%~2\BackgroundMaterialBaker.exe" "%~1" "%~3\Assets\Background\materials-v1.pack"
if errorlevel 1 exit /b 1
rem Satisfy MSBuild's output timestamp when changed inputs yield identical pixels.
set "bundle=%~3\Assets\Background\materials-v1.pack"
copy /b "%bundle%"+,, "%bundle%" >nul
if errorlevel 1 exit /b 1
if /i "%~4"=="--buildings" "%~2\BackgroundMaterialBaker.exe" "%~1" "%~3\Assets\Models\Materials\building-pbr-v1.pack" --buildings
exit /b %errorlevel%
