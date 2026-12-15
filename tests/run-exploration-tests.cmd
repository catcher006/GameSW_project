@echo off
setlocal
pushd "%~dp0.."
set "terrainVsPath=%TEMP%\world-background-toolchain-%RANDOM%.txt"
set "terrainVsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
rem Match the game's v145 toolset and GLFW dependency.
"%terrainVsWhere%" -latest -version "[18.0,19.0)" -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath >"%terrainVsPath%"
for /f "usebackq tokens=*" %%i in ("%terrainVsPath%") do set "terrainVsRoot=%%i"
del "%terrainVsPath%"
if not defined terrainVsRoot exit /b 1
rem Build before vcvarsall. Custom material rules initialise their own compiler
rem and composing developer shell environments can exceed the cmd PATH limit.
"%terrainVsRoot%\MSBuild\Current\Bin\MSBuild.exe" SimpleGame.sln /p:Configuration=Debug /p:Platform=x86 /p:PreferredToolArchitecture=x64 /m /v:minimal
if errorlevel 1 exit /b 1
call "%terrainVsRoot%\VC\Auxiliary\Build\vcvarsall.bat" amd64_x86 >nul
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MDd /std:c++14 /utf-8 tests\AssetCacheTests.cpp /FoDebug\AssetCacheTests.obj /FeDebug\AssetCacheTests.exe
if errorlevel 1 exit /b 1
Debug\AssetCacheTests.exe
if errorlevel 1 exit /b 1
cl /nologo /EHsc /MDd /std:c++14 /utf-8 tests\ExplorationTests.cpp SimpleGame\Debug\PrototypeWorld.obj SimpleGame\Debug\ResidentRoutine.obj SimpleGame\Debug\ResidentSocial.obj SimpleGame\Debug\ResidentInteraction.obj SimpleGame\Debug\ResidentTrade.obj SimpleGame\Debug\PlayerInteraction.obj SimpleGame\Debug\PlayerBackpack.obj SimpleGame\Debug\WorldMovement.obj SimpleGame\Debug\WorldTerrain.obj SimpleGame\Debug\PublicTransit.obj SimpleGame\Debug\TrafficRouting.obj SimpleGame\Debug\WorldRendering.obj SimpleGame\Debug\WorldGroundRendering.obj SimpleGame\Debug\WorldActorRendering.obj SimpleGame\Debug\WorldMonitoring.obj SimpleGame\Debug\ModularBuildingData.obj SimpleGame\Debug\ModularBuildingModel.obj SimpleGame\Debug\WorldExploration.obj SimpleGame\Debug\WorldGeneration.obj SimpleGame\Debug\WorldMap.obj SimpleGame\Debug\WorldRooms.obj SimpleGame\Debug\WorldInventory.obj SimpleGame\Debug\WorldProduction.obj SimpleGame\Debug\WorldGuards.obj SimpleGame\Debug\WorldHousing.obj SimpleGame\Debug\WorldResidents.obj SimpleGame\Debug\WorldNavigation.obj SimpleGame\Debug\WorldSave.obj SimpleGame\Debug\WorldLoad.obj SimpleGame\Debug\Renderer.obj SimpleGame\Debug\RendererPicking.obj SimpleGame\Debug\RendererMeshes.obj SimpleGame\Debug\RendererPrimitives.obj SimpleGame\Debug\RendererShaders.obj SimpleGame\Debug\RendererSprites.obj SimpleGame\Debug\RendererPlayer.obj SimpleGame\Debug\PlayerModelRenderer.obj SimpleGame\Debug\BackgroundRenderer.obj SimpleGame\Debug\Actor.obj SimpleGame\Debug\SceneGraph.obj SimpleGame\Debug\stdafx.obj /FoDebug\ExplorationTests.obj /FeDebug\ExplorationTests.exe /link /OPT:NOREF /OPT:NOICF /LIBPATH:SimpleGame\Dependencies opengl32.lib glew32.lib /LIBPATH:SimpleGame\Dependencies\GLFW\Win32 glfw3dll.lib user32.lib gdi32.lib
if errorlevel 1 exit /b 1
Debug\ExplorationTests.exe %*
set "terrainResult=%errorlevel%"
popd
exit /b %terrainResult%
