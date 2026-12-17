@echo off
call "C:\Program Files\Microsoft Visual Studio\18\VC\Auxiliary\Build\vcvarsall.bat" x64
cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\build"
msbuild SpectrumCompare.slnx /p:Configuration=Release /p:Platform=x64 /m:8