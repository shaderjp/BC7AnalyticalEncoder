@echo off
setlocal
cd /d "%~dp0.."
set "VS=%~2"
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -winsdk=10.0.26100.0 -no_logo || exit /b 1
set "PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
cmake -G Ninja -S ThirdParty/DirectXTex -B "%~3" -DCMAKE_BUILD_TYPE=%1 -DBUILD_TOOLS=OFF -DBUILD_SAMPLE=OFF -DBUILD_DX11=ON -DBUILD_DX12=OFF -DBC_USE_OPENMP=OFF || exit /b 1
cmake --build "%~3" --target DirectXTex --parallel 8 || exit /b 1
