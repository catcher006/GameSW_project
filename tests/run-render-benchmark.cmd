@echo off
setlocal
pushd "%~dp0.."
set "terrainVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "tokens=*" %%i in ('"%terrainVsWhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "terrainVsRoot=%%i"
if not defined terrainVsRoot exit /b 1
call "%terrainVsRoot%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
msbuild SimpleGame.sln /p:Configuration=Debug /p:Platform=x86 /m /v:minimal
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MDd /std:c++14 /utf-8 tests\RenderBenchmark.cpp SimpleGame\Debug\PrototypeWorld.obj SimpleGame\Debug\WorldExploration.obj SimpleGame\Debug\Renderer.obj SimpleGame\Debug\Actor.obj SimpleGame\Debug\SceneGraph.obj SimpleGame\Debug\stdafx.obj /FoDebug\RenderBenchmark.obj /FeDebug\RenderBenchmark.exe /link /OPT:NOREF /OPT:NOICF /LIBPATH:SimpleGame\Dependencies opengl32.lib glew32.lib freeglut.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
cd SimpleGame
..\Debug\RenderBenchmark.exe %*
set "terrainResult=%errorlevel%"
popd
exit /b %terrainResult%
