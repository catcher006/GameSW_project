@echo off
setlocal
pushd "%~dp0.."
set "testOut=Release"
set "testToolArch=amd64_x86"
if /i "%REASCEND_TEST_PLATFORM%"=="x64" (
    set "testOut=x64\Release"
    set "testToolArch=amd64"
)
if not exist "%testOut%" mkdir "%testOut%"
set "junctionVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
"%junctionVsWhere%" -latest -version "[18.0,19.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath >%testOut%\junction-toolchain-path.txt
for /f "usebackq tokens=*" %%i in ("%testOut%\junction-toolchain-path.txt") do set "junctionVsRoot=%%i"
del %testOut%\junction-toolchain-path.txt
if not defined junctionVsRoot exit /b 1
call "%junctionVsRoot%\VC\Auxiliary\Build\vcvarsall.bat" %testToolArch% >nul
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 tests\JunctionGroundTests.cpp /Fo%testOut%\JunctionGroundTests.obj /Fe%testOut%\JunctionGroundTests.exe
if errorlevel 1 exit /b 1
%testOut%\JunctionGroundTests.exe
set "junctionResult=%errorlevel%"
popd
exit /b %junctionResult%
