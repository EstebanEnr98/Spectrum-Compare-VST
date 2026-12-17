# Automated VST3 build script - runs within VS Developer Command Prompt
param(
    [string]$ProjectPath = "C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare"
)

Write-Host "=== Spectrum Compare VST3 Auto-Build ===" -ForegroundColor Cyan
Write-Host "Project: $ProjectPath" -ForegroundColor Gray

# Find cmake
$cmakePaths = @(
    "C:\Users\locop\Downloads\cmake-4.1.0\cmake-4.1.0-windows-x86_64\bin\cmake.exe",
    "C:\Program Files\CMake\bin\cmake.exe",
    (Get-Command cmake -ErrorAction SilentlyContinue).Source
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1

if (-not $cmakePaths) {
    Write-Error "CMake not found"
    exit 1
}
$cmake = $cmakePaths
Write-Host "Using CMake: $cmake" -ForegroundColor Gray

# Find VS Developer Command Prompt
$vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat"
if (-not (Test-Path $vcvars)) {
    Write-Error "VCVars not found"
    exit 1
}

$msbuild = "C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe"
if (-not (Test-Path $msbuild)) {
    Write-Error "MSBuild not found"
    exit 1
}

$buildDir = Join-Path $ProjectPath "build"
Write-Host "=== Cleaning ===" -ForegroundColor Yellow
if (Test-Path $buildDir) { Remove-Item -Recurse -Force $buildDir -ErrorAction SilentlyContinue }
New-Item -ItemType Directory -Path $buildDir | Out-Null

# Build command to run inside VS Developer Command Prompt
$buildScript = @"
cd /d "$buildDir"
"$cmake" -G "Visual Studio 18 2026" -A x64 -DCMAKE_BUILD_TYPE=Release ..
if errorlevel 1 (
    "$cmake" -G "Visual Studio 17 2022" -A x64 -T v143 -DCMAKE_BUILD_TYPE=Release ..
)
if errorlevel 1 exit /b 1

"$env:ProgramFiles\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe" SpectrumCompare.sln /p:Configuration=Release /p:Platform=x64 /v:minimal
if errorlevel 1 exit /b 1
"@

# Write batch file
$batPath = Join-Path $ProjectPath "build_vst3.bat"
$buildScript | Out-File -FilePath $batPath -Encoding ASCII

Write-Host "Running build in VS Developer Command Prompt..." -ForegroundColor Cyan
$vcvarsCmd = "& `"$vcvars`" x64 && `"$batPath`""
$result = & cmd /c $vcvarsCmd 2>&1
$exitCode = $LASTEXITCODE

Write-Host $result

# Check result
$vst3Path = Join-Path $ProjectPath "build\SpectrumCompare_artefacts\Release\VST3\Spectrum Compare.vst3"
$dllPath = Join-Path $vst3Path "Contents\x86_64-win\Spectrum Compare.vst3"

if ($exitCode -eq 0 -and (Test-Path $dllPath)) {
    $size = (Get-Item $dllPath).Length / 1MB
    Write-Host "`nSUCCESS! VST3 built: $dllPath ($([math]::Round($size,1)) MB)" -ForegroundColor Green
    
    # Auto-install to user VST3 folder
    $userVst3 = Join-Path $env:LOCALAPPDATA "Programs\Common\VST3\Spectrum Compare.vst3"
    if (Test-Path $userVst3) { Remove-Item -Recurse -Force $userVst3 }
    Copy-Item (Join-Path $ProjectPath "build\SpectrumCompare_artefacts\Release\VST3\Spectrum Compare.vst3") (Join-Path $env:LOCALAPPDATA "Programs\Common\VST3\Spectrum Compare.vst3") -Recurse -Force
    Write-Host "Installed to: $userVst3" -ForegroundColor Green
    Write-Host "`nDone! Open FL Studio -> Plugin Manager -> Find plugins" -ForegroundColor Cyan
    exit 0
} else {
    Write-Error "Build failed or VST3 not found"
    exit 1
}