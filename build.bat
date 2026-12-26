@echo off
rem Run from "x64 Native Tools Command Prompt for VS 2022". Needs git and cmake.
cd /d "%~dp0"
if not exist extern\CommonLibSSE-NG (
  git clone https://github.com/CharmedBaryon/CommonLibSSE-NG extern\CommonLibSSE-NG || exit /b 1
  git -C extern\CommonLibSSE-NG checkout b93280e832f263dbef44e44cbe2936622a02f91a || exit /b 1
)
if not exist extern\vcpkg (
  git clone https://github.com/microsoft/vcpkg extern\vcpkg || exit /b 1
  call extern\vcpkg\bootstrap-vcpkg.bat || exit /b 1
)
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE=%CD%/extern/vcpkg/scripts/buildsystems/vcpkg.cmake -DVCPKG_TARGET_TRIPLET=x64-windows-static-md || exit /b 1
cmake --build build --config Release || exit /b 1
echo DLL: %CD%\build\Release\SprintBump.dll
