@echo off
setlocal
pushd "%~dp0.."
set "terrainVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "tokens=*" %%i in ('"%terrainVsWhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "terrainVsRoot=%%i"
if not defined terrainVsRoot exit /b 1
call "%terrainVsRoot%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 exit /b 1
msbuild SimpleGame.sln /p:Configuration=Release /p:Platform=x86 /m /v:minimal
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /O2 /DNDEBUG /std:c++14 /utf-8 tests\RenderBenchmark.cpp SimpleGame\Release\PrototypeWorld.obj SimpleGame\Release\WorldExploration.obj SimpleGame\Release\Renderer.obj SimpleGame\Release\Actor.obj SimpleGame\Release\SceneGraph.obj SimpleGame\Release\stdafx.obj /FoRelease\RenderBenchmark.obj /FeRelease\RenderBenchmark.exe /link /LTCG /OPT:NOREF /OPT:NOICF /LIBPATH:SimpleGame\Dependencies opengl32.lib glew32.lib freeglut.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
cd SimpleGame
..\Release\RenderBenchmark.exe %*
set "terrainResult=%errorlevel%"
popd
exit /b %terrainResult%
