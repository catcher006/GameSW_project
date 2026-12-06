@echo off
setlocal
pushd "%~dp0.."
set "livingVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "testOut=Release"
set "testToolArch=amd64_x86"
if /i "%REASCEND_TEST_PLATFORM%"=="x64" (
    set "testOut=x64\Release"
    set "testToolArch=amd64"
)
if not exist "%testOut%" mkdir "%testOut%"
"%livingVsWhere%" -latest -version "[18.0,19.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath >%testOut%\living-toolchain-path.txt
for /f "usebackq tokens=*" %%i in ("%testOut%\living-toolchain-path.txt") do set "livingVsRoot=%%i"
del %testOut%\living-toolchain-path.txt
if not defined livingVsRoot exit /b 1
call "%livingVsRoot%\VC\Auxiliary\Build\vcvarsall.bat" %testToolArch% >nul
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /std:c++14 /utf-8 /c SimpleGame\ModularBuildingModel.cpp /Fo%testOut%\LivingTestModularBuildingModel.obj
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /std:c++14 /utf-8 /c SimpleGame\ModularBuildingData.cpp /Fo%testOut%\LivingTestModularBuildingData.obj
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /std:c++14 /utf-8 %testOut%\LivingTestModularBuildingModel.obj %testOut%\LivingTestModularBuildingData.obj tests\LivingBuildingTests.cpp /Fo%testOut%\LivingBuildingTests.obj /Fe%testOut%\LivingBuildingTests.exe
if errorlevel 1 exit /b 1
%testOut%\LivingBuildingTests.exe
set "livingResult=%errorlevel%"
popd
exit /b %livingResult%
