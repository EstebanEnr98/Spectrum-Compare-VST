@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64
msbuild "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\build\SpectrumCompare.slnx" /p:Configuration=Release /p:Platform=x64 /m:8