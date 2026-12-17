@echo off
set JAVA_HOME=C:\Users\locop\Downloads\Herramientas_REA\jdk-21\jdk-21.0.5+11
set GHIDRA_INSTALL_DIR=C:\Users\locop\Downloads\Herramientas_REA\ghidra\ghidra_12.1.4_PUBLIC
set REA_ANALYSIS_PROVIDER=ghidra
set GHIDRA_MAXMEM=2G
set GHIDRA_HEADLESS_MAXMEM=2G
cd /d "C:\Users\locop\Downloads\SpectrumCompare"
support\analyzeHeadless.bat "ghidra_analysis\metting_v6" -import "Metering v6.vst3\Contents\x86_64-win\Metering v6.vst3" -process -analysis -deleteProject