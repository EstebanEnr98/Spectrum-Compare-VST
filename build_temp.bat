@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -arch=x64 -no_logo
cd C:\Users\locop\Downloads\SpectrumCompare\build
msbuild SpectrumCompare_VST3.vcxproj /p:Configuration=Release /p:Platform=x64 /t:Build /m /v:m /nologo