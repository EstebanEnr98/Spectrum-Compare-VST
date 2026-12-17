cd C:\Users\locop\Downloads\SpectrumCompare\build
cmake --build . --config Release --parallel 4 2>&1 | Tee-Object -FilePath cmake_build.log | Select-Object -First 200