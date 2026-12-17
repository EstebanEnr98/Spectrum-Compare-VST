@echo off
call "C:\Program Files\Microsoft Visual Studio\18\VC\Auxiliary\Build\vcvarsall.bat" x64
cmake --build "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\build" --config Release --parallel 8