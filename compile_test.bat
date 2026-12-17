@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare"
cl /std:c++17 /O2 /EHsc test_fft_compare.cpp /Fe:test_fft_compare.exe