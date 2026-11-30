@echo off
setlocal
pushd "%~dp0.."
set "livingVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist Release mkdir Release
"%livingVsWhere%" -latest -version "[18.0,19.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath >Release\living-toolchain-path.txt
for /f "usebackq tokens=*" %%i in ("Release\living-toolchain-path.txt") do set "livingVsRoot=%%i"
del Release\living-toolchain-path.txt
if not defined livingVsRoot exit /b 1
call "%livingVsRoot%\VC\Auxiliary\Build\vcvarsall.bat" amd64_x86 >nul
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /std:c++14 /utf-8 tests\LivingBuildingTests.cpp /FoRelease\LivingBuildingTests.obj /FeRelease\LivingBuildingTests.exe
if errorlevel 1 exit /b 1
Release\LivingBuildingTests.exe
set "livingResult=%errorlevel%"
popd
exit /b %livingResult%
