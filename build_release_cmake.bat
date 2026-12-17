@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare"
if exist build_release rmdir /s /q build_release
cmake -B build_release -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release -DSPECTRUM_BUILD_TESTS=ON
cmake --build build_release --config Release