cd C:\Users\locop\Downloads\SpectrumCompare\build
$cmake = "C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
& $cmake --build . --config Release --parallel 4 2>&1 | Tee-Object -FilePath cmake_build.log | Select-Object -First 200