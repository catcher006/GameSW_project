@echo off
setlocal
pushd "%~dp0..\.."
set "cameraVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "tokens=*" %%i in ('"%cameraVsWhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "cameraVsRoot=%%i"
if not defined cameraVsRoot exit /b 1
call "%cameraVsRoot%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
if not exist Release mkdir Release
call tools\build-background-materials.cmd SimpleGame Release\camera-material-build Release
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 tests\BackgroundDataTests.cpp /FoRelease\BackgroundDataTests.obj /FeRelease\BackgroundDataTests.exe
if errorlevel 1 exit /b 1
Release\BackgroundDataTests.exe
if errorlevel 1 exit /b 1
for /f %%t in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMddHHmmssfff"') do set "cameraBuildTag=%%t"
if not defined cameraBuildTag exit /b 1
set "cameraPreviewFile=CameraPreview-%cameraBuildTag%.exe"
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 /c SimpleGame\BackgroundRenderer.cpp /FoRelease\BackgroundRenderer-preview.obj
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 tools\camera-preview\CameraPreview.cpp Release\BackgroundRenderer-preview.obj /FoRelease\CameraPreview.obj /FeRelease\%cameraPreviewFile% /link /LIBPATH:SimpleGame\Dependencies opengl32.lib glew32.lib /LIBPATH:SimpleGame\Dependencies\GLFW\Win32 glfw3dll.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
if not exist Release\glew32.dll if exist Debug\glew32.dll copy /y Debug\glew32.dll Release\glew32.dll >nul
copy /y SimpleGame\Dependencies\GLFW\Win32\glfw3.dll Release\glfw3.dll >nul
if errorlevel 1 exit /b 1
if not exist Release\glew32.dll exit /b 1
if not exist Release\glfw3.dll exit /b 1
echo %cameraPreviewFile%>Release\camera-preview-current.txt
popd
exit /b 0
