@echo off
cd /d C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\build_release
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
cmake -DSPECTRUM_BUILD_TESTS=ON ..
cmake --build . --config Release --target TestFFTDirect