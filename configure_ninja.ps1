cd "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare"
if (Test-Path build3) { Remove-Item build3 -Recurse -Force }
& cmake -G "Ninja" -DCMAKE_C_COMPILER=cl.exe -DCMAKE_CXX_COMPILER=cl.exe -B build3