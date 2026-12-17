@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64

cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\build"

"C:\Users\locop\Downloads\cmake-4.1.0\cmake-4.1.0-windows-x86_64\bin\cmake.exe" -G "Visual Studio 18 2026" -A x64 -DCMAKE_BUILD_TYPE=Release ..
if errorlevel 1 (
    "C:\Users\locop\Downloads\cmake-4.1.0\cmake-4.1.0-windows-x86_64\bin\cmake.exe" -G "Visual Studio 17 2022" -A x64 -T v143 -DCMAKE_BUILD_TYPE=Release ..
)
if errorlevel 1 exit /b 1

"C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" SpectrumCompare.sln /p:Configuration=Release /p:Platform=x64 /v:minimal
if errorlevel 1 exit /b 1

echo BUILD_SUCCESS