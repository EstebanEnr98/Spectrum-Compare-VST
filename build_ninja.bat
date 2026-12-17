@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64

set PATH=%PATH%;C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64;C:\Users\locop\Downloads\ninja

cd /d "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare\build"

"C:\Users\locop\Downloads\cmake-4.1.0\cmake-4.1.0-windows-x86_64\bin\cmake.exe" -G "Ninja" ^
  -DCMAKE_C_COMPILER="C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/14.52.37025/bin/Hostx64/x64/cl.exe" ^
  -DCMAKE_CXX_COMPILER="C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/14.52.37025/bin/Hostx64/x64/cl.exe" ^
  -DCMAKE_RC_COMPILER="C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/rc.exe" ^
  -DCMAKE_MAKE_PROGRAM="C:/Users/locop/Downloads/ninja/ninja.exe" ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_CXX_FLAGS="/std:c++17" ^
  ..

if errorlevel 1 exit /b 1

"C:\Users\locop\Downloads\ninja\ninja.exe"
if errorlevel 1 exit /b 1

echo BUILD_SUCCESS