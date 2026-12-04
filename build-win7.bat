@echo off
setlocal
set "PATH=C:\mingw64-win7\bin;%~dp0build-win7\vulkan-deps\mingw64\bin;%PATH%"

cmake --preset win7-mingw64-release %*
if errorlevel 1 exit /b %errorlevel%

cmake --build build-win7 --target retro retro-server ggml-vulkan -j %NUMBER_OF_PROCESSORS%
if errorlevel 1 exit /b %errorlevel%

echo.
echo Build succeeded: build-win7\bin\retro.exe, retro-server.exe, and ggml-vulkan.dll
