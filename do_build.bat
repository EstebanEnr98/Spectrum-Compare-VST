@echo off
call "C:\Program Files\Microsoft Visual Studio\18\VC\Auxiliary\Build\vcvarsall.bat" x64
cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare"
cmake -G "Ninja" -B build_ninja
cmake --build build_ninja --config Release --parallel 8