@echo off
setlocal
pushd "%~dp0.."
call tools\camera-preview\build.cmd
if errorlevel 1 exit /b 1
set /p cameraPreviewFile=<Release\camera-preview-current.txt
cd SimpleGame
"..\Release\%cameraPreviewFile%" --verify
set "cameraResult=%errorlevel%"
popd
exit /b %cameraResult%
