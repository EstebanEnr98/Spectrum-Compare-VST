@echo off
setlocal

echo ========================================
echo Building Spectrum Compare VST3
echo ========================================

call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvarsall.bat" x64

set SRC_DIR=C:\Users\locop\OneDrive\Escritorio\Trabajo\SpectrumCompare
set BUILD_DIR=%SRC_DIR%\build
set JUCE_DIR=%BUILD_DIR%\JUCE\modules

mkdir %BUILD_DIR% 2>nul
cd /d %BUILD_DIR%

echo.
echo [1/4] Compiling PluginProcessor.cpp...
cl /c /EHsc /MD /std:c++17 /O2 /DNDEBUG ^
  /I "%BUILD_DIR%" ^
  /I "%JUCE_DIR%" ^
  /I "%JUCE_DIR%\juce_audio_processors\format_types\VST3_SDK" ^
  /I "%SRC_DIR%\Source" ^
  /I "%SRC_DIR%\third_party\libebur128" ^
  /I "%SRC_DIR%\third_party\libebur128\queue" ^
  /DJUCE_WEB_BROWSER=0 /DJUCE_USE_CURL=0 /DJUCE_VST3_CAN_REPLACE_VST2=0 /D_USE_MATH_DEFINES ^
  /DJUCE_MODULE_AVAILABLE_juce_audio_plugin_client=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_audio_processors=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_gui_extra=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_gui_basics=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_graphics=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_events=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_core=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_data_structures=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_audio_basics=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_audio_utils=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_audio_formats=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_audio_devices=1 ^
  /DJUCE_MODULE_AVAILABLE_juce_dsp=1 ^
  "%SRC_DIR%\Source\PluginProcessor.cpp" ^
  "%SRC_DIR%\Source\PluginEditor.cpp"

if errorlevel 1 (
  echo ERROR: Compilation failed
  exit /b 1
)

echo.
echo [2/4] Compiling libebur128...
cl /c /MD /O2 /DNDEBUG ^
  /I "%SRC_DIR%\third_party\libebur128" ^
  /I "%SRC_DIR%\third_party\libebur128\queue" ^
  /D_USE_MATH_DEFINES ^
  "%SRC_DIR%\third_party\libebur128\ebur128.c"

if errorlevel 1 (
  echo ERROR: libebur128 compilation failed
  exit /b 1
)

echo.
echo [3/4] Linking VST3 DLL...
link /DLL /OUT:"Spectrum Compare.vst3" ^
  PluginProcessor.obj PluginEditor.obj ebur128.obj ^
  "%JUCE_DIR%\juce_audio_utils.lib" ^
  "%JUCE_DIR%\juce_dsp.lib" ^
  "%JUCE_DIR%\juce_audio_processors.lib" ^
  "%JUCE_DIR%\juce_gui_extra.lib" ^
  "%JUCE_DIR%\juce_gui_basics.lib" ^
  "%JUCE_DIR%\juce_graphics.lib" ^
  "%JUCE_DIR%\juce_core.lib" ^
  "%JUCE_DIR%\juce_audio_basics.lib" ^
  "%JUCE_DIR%\juce_audio_formats.lib" ^
  "%JUCE_DIR%\juce_audio_devices.lib" ^
  "%JUCE_DIR%\juce_data_structures.lib" ^
  /MACHINE:X64 /SUBSYSTEM:WINDOWS,5.02 ^
  /DYNAMICBASE /NXCOMPAT /MANIFEST:EMBED,ID=2 /LARGEADDRESSAWARE ^
  /OPT:REF /OPT:ICF

if errorlevel 1 (
  echo ERROR: Linking failed
  exit /b 1
)

echo.
echo [4/4] Creating VST3 bundle...
set VST3_DIR=%BUILD_DIR%\SpectrumCompare.vst3\Contents\x86_64-win
mkdir %VST3_DIR% 2>nul
copy "Spectrum Compare.vst3" "%VST3_dir%\Spectrum Compare.vst3" >nul

mkdir "%BUILD_DIR%\SpectrumCompare.vst3\Contents\Resources" 2>nul

echo {"moduleVersion":"1.0.0","name":"Spectrum Compare","type":"kVST3Component","factoryClassName":"SpectrumCompareVST3Factory","classInfo":[{"cid":"5370436F-496E-4175-0000-000000000000","name":"Spectrum Compare","category":"Fx","subCategories":"Analyzer","classFlags":"Discardable|LicenseCheck","componentType":"kVST3Component"}]} > "%BUILD_DIR%\SpectrumCompare.vst3\Contents\Resources\moduleinfo.json"

echo {"version":"0.3.4","name":"Spectrum Compare","vendor":"Independent Audio","description":"Spectrum Compare - FFT analyzer matching Metering v6","category":"Fx","subCategories":"Analyzer","format":"VST3"} > "%BUILD_DIR%\SpectrumCompare.vst3\Contents\Resources\pluginmetadata.json"

echo.
echo ========================================
echo BUILD COMPLETE!
echo ========================================
echo VST3 location: %BUILD_DIR%\SpectrumCompare.vst3
echo.
echo Copy this folder to:
echo   C:\Program Files\Common Files\VST3\
echo   or
echo   C:\Users\%USERNAME%\AppData\Local\Programs\Common\VST3\
echo.
