@echo off
setlocal

:: Setup Visual Studio environment
call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -no_logo

:: Navigate to build directory
cd /d "C:\Users\locop\Downloads\SpectrumCompare\build"

:: Build the test project
msbuild "SpectrumAnalyzerMeasure.vcxproj" /p:Configuration=Release /t:Build /m

endlocal