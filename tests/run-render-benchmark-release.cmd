@echo off
setlocal
pushd "%~dp0.."
set "terrainVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
rem The game targets v145: keep MSBuild, cl and its PDB DLLs on the same VS 18 toolchain.
if not exist Release mkdir Release
"%terrainVsWhere%" -latest -version "[18.0,19.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath >Release\terrain-toolchain-path.txt
for /f "usebackq tokens=*" %%i in ("Release\terrain-toolchain-path.txt") do set "terrainVsRoot=%%i"
del Release\terrain-toolchain-path.txt
if not defined terrainVsRoot exit /b 1
rem Build before vcvarsall. Custom material rules initialise their own compiler
rem and composing developer shell environments can exceed the cmd PATH limit.
"%terrainVsRoot%\MSBuild\Current\Bin\MSBuild.exe" SimpleGame.sln /p:Configuration=Release /p:Platform=x86 /p:PreferredToolArchitecture=x64 /m /v:minimal
if errorlevel 1 exit /b 1
call "%terrainVsRoot%\VC\Auxiliary\Build\vcvarsall.bat" amd64_x86 >nul
if errorlevel 1 exit /b 1
rem Offline input, menu and audio checks. No window or sound device.
if not "%~1"=="" goto benchmark
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 tests\GameSoundTests.cpp /FoRelease\GameSoundTests.obj /FeRelease\GameSoundTests.exe
if errorlevel 1 exit /b 1
Release\GameSoundTests.exe
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MD /O2 /std:c++14 /utf-8 tests\StartScreenTests.cpp SimpleGame\Release\HudArtwork.obj SimpleGame\Release\stdafx.obj /FoRelease\StartScreenTests.obj /FeRelease\StartScreenTests.exe /link /LTCG gdiplus.lib gdi32.lib user32.lib ole32.lib
if errorlevel 1 exit /b 1
Release\StartScreenTests.exe
if errorlevel 1 exit /b 1
:benchmark
cl /nologo /EHsc /MD /O2 /DNDEBUG /std:c++14 /utf-8 tests\RenderBenchmark.cpp SimpleGame\Release\PrototypeWorld.obj SimpleGame\Release\ResidentRoutine.obj SimpleGame\Release\ResidentSocial.obj SimpleGame\Release\ResidentInteraction.obj SimpleGame\Release\ResidentTrade.obj SimpleGame\Release\PlayerInteraction.obj SimpleGame\Release\PlayerBackpack.obj SimpleGame\Release\WorldMovement.obj SimpleGame\Release\WorldTerrain.obj SimpleGame\Release\PublicTransit.obj SimpleGame\Release\TrafficRouting.obj SimpleGame\Release\WorldRendering.obj SimpleGame\Release\WorldGroundRendering.obj SimpleGame\Release\WorldActorRendering.obj SimpleGame\Release\WorldMonitoring.obj SimpleGame\Release\ModularBuildingData.obj SimpleGame\Release\ModularBuildingModel.obj SimpleGame\Release\WorldExploration.obj SimpleGame\Release\WorldGeneration.obj SimpleGame\Release\WorldMap.obj SimpleGame\Release\WorldRooms.obj SimpleGame\Release\WorldInventory.obj SimpleGame\Release\WorldProduction.obj SimpleGame\Release\WorldGuards.obj SimpleGame\Release\WorldHousing.obj SimpleGame\Release\WorldResidents.obj SimpleGame\Release\WorldNavigation.obj SimpleGame\Release\WorldSave.obj SimpleGame\Release\WorldLoad.obj SimpleGame\Release\Renderer.obj SimpleGame\Release\RendererPicking.obj SimpleGame\Release\RendererMeshes.obj SimpleGame\Release\RendererPrimitives.obj SimpleGame\Release\RendererShaders.obj SimpleGame\Release\RendererSprites.obj SimpleGame\Release\RendererPlayer.obj SimpleGame\Release\PlayerModelRenderer.obj SimpleGame\Release\BackgroundRenderer.obj SimpleGame\Release\Actor.obj SimpleGame\Release\SceneGraph.obj SimpleGame\Release\stdafx.obj /FoRelease\RenderBenchmark.obj /FeRelease\RenderBenchmark.exe /link /LTCG /LARGEADDRESSAWARE /OPT:NOREF /OPT:NOICF /LIBPATH:SimpleGame\Dependencies opengl32.lib glew32.lib /LIBPATH:SimpleGame\Dependencies\GLFW\Win32 glfw3dll.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
cd SimpleGame
..\Release\RenderBenchmark.exe %*
set "terrainResult=%errorlevel%"
popd
exit /b %terrainResult%
