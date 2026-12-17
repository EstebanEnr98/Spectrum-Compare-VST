$msbuild = "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe"
$sln = "C:\Users\locop\Downloads\SpectrumCompare\build\SpectrumCompare.sln"
& $msbuild $sln /p:Configuration=Release /p:Platform=x64 /m 2>&1 | Tee-Object -FilePath build.log | Select-Object -First 200