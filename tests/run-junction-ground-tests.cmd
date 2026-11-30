@echo off
setlocal
pushd "%~dp0.."
if not exist Release mkdir Release
set "junctionVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
"%junctionVsWhere%" -latest -version "[17.0,18.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath >Release\junction-toolchain-path.txt
for /f "usebackq tokens=*" %%i in ("Release\junction-toolchain-path.txt") do set "junctionVsRoot=%%i"
del Release\junction-toolchain-path.txt
if not defined junctionVsRoot exit /b 1
call "%junctionVsRoot%\VC\Auxiliary\Build\vcvarsall.bat" amd64_x86 >nul
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 tests\JunctionGroundTests.cpp /FoRelease\JunctionGroundTests.obj /FeRelease\JunctionGroundTests.exe
if errorlevel 1 exit /b 1
Release\JunctionGroundTests.exe
set "junctionResult=%errorlevel%"
popd
exit /b %junctionResult%
