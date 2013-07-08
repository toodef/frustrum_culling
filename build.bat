@echo off
setlocal
cd /d "%~dp0"
if not exist build (
  cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 1
)
cmake --build build || exit /b 1
echo.
echo built: build\frustrum_culling_cpp.exe
