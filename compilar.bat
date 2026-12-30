@echo off
cd /d "%~dp0"
cmake -B build -A x64 || goto :e
cmake --build build --config Release || goto :e
echo VST3 en build\KOFX_artefacts\Release\VST3
pause
exit /b
:e
echo Error: copia el texto de arriba
pause
