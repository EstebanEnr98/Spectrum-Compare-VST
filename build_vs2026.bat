@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
set PATH=%PATH%;C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\bin\Hostx64\x64
set PATH=%PATH%;C:\Program Files (x86)\Windows Kits\10\bin\10.0.19041.0\x64
set PATH=%PATH%;C:\Program Files (x86)\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin
cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare"
if exist build rmdir /s /q build
cmake -B build -G "NMake Makefiles"
if errorlevel 1 exit /b 1
cmake --build build --config Release