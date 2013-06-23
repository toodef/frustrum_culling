@echo off
rem Run the demo; extra arguments are passed through (--count, --mode, ...).
cd /d "%~dp0"
build\frustrum_culling_cpp.exe %*
