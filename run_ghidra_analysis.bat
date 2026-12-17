@echo off
setlocal
cd /d "C:\Users\locop\Downloads\SpectrumCompare"
"C:\Users\locop\Downloads\Herramientas_REA\ghidra\ghidra_12.1.4_PUBLIC\support\analyzeHeadless.bat" "ghidra_analysis" "metting_v6" -import "C:\Users\locop\Downloads\SpectrumCompare\Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3" -noanalysis > "C:\Users\locop\Downloads\SpectrumCompare\ghidra_analysis\analysis.log" 2>&1
echo Exit code: %ERRORLEVEL%
endlocal