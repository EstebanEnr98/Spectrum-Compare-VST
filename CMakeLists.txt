cmake_minimum_required(VERSION 3.22)
project(UltimateReference VERSION 0.9.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_VS_PLATFORM_TOOLSET v145)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(
    UltimateReference
    VERSION 0.9.0
    BUNDLE_ID com.independentaudio.ultimatereference
    COMPANY_NAME "Independent Audio"
    PLUGIN_MANUFACTURER_CODE InAu
    PLUGIN_CODE UlRf
    FORMATS VST3
    PRODUCT_NAME "Ultimate Reference"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
)

juce_generate_juce_header(UltimateReference)

# v0.84 opt CPU: LTO en Release (inlining entre unidades de compilacion;
# misma numerica /fp:precise, sin cambio de comportamiento)
set_property (TARGET UltimateReference PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

if (MSVC)
    string(APPEND CMAKE_CXX_FLAGS " /utf-8")
endif()

target_sources(
    UltimateReference PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/SettingsPanel.cpp
    Source/ReferencePanel.cpp
    Source/CustomPresets.h
    Source/PresetData.h
    Source/MeterBallistics.h
    Source/FftAnalyzer.cpp
    Source/RtaBank.cpp
    Source/Spectrogram.cpp
    Source/DynamicRange.cpp
    Source/PhaseScope.cpp
    Source/VuPpm.cpp
    Source/MovingRms.h
    Source/PeakMeter.cpp
    Source/FissionEngine.cpp
    Source/FissionEngine.h
    Source/StemDSP.h
    Source/Biquad.h
    third_party/libebur128/ebur128.c
)

target_include_directories(
    UltimateReference PRIVATE
    third_party/libebur128/queue
    third_party/libebur128
)

# Fase 1b stems IA: ONNX Runtime (headers at build time only; the dll is
# loaded at runtime from inside the .vst3 bundle and copied post-build).
include(cmake/OnnxRuntime.cmake)
target_include_directories(UltimateReference SYSTEM PRIVATE ${ORT_INCLUDE_DIRS})
target_compile_definitions(UltimateReference PRIVATE ORT_API_MANUAL_INIT=1)

if(TARGET UltimateReference_VST3)
    list(LENGTH ORT_RUNTIME_FILES _ort_n)
    math(EXPR _ort_last "${_ort_n} - 1")
    foreach(_ort_i RANGE 0 ${_ort_last} 2)
        math(EXPR _ort_j "${_ort_i} + 1")
        list(GET ORT_RUNTIME_FILES ${_ort_i} _ort_src)
        list(GET ORT_RUNTIME_FILES ${_ort_j} _ort_dst)
        add_custom_command(TARGET UltimateReference_VST3 POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_ort_src}" "$<TARGET_FILE_DIR:UltimateReference_VST3>/${_ort_dst}"
            VERBATIM)
    endforeach()
endif()

target_compile_definitions(
    UltimateReference PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1 # v0.82: decodificar MP3 (referencias y banco)
    JUCE_VST3_CAN_REPLACE_VST2=0
    _USE_MATH_DEFINES
)

target_link_libraries(
    UltimateReference
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

option(SPECTRUM_BUILD_TESTS "Build selected regression tests" OFF)

if(SPECTRUM_BUILD_TESTS)
    juce_add_console_app(
        SpectrumPeakHoldTest
        PRODUCT_NAME "Spectrum Peak Hold Test"
    )
    target_sources(SpectrumPeakHoldTest PRIVATE tests/peak_hold.cpp)
    target_link_libraries(SpectrumPeakHoldTest PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumPeakHoldTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128)
    target_compile_definitions(SpectrumPeakHoldTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumPresetFeatures
        PRODUCT_NAME "Spectrum Preset Features"
    )
    target_sources(SpectrumPresetFeatures PRIVATE tests/preset_features.cpp)
    target_link_libraries(SpectrumPresetFeatures PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumPresetFeatures PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128)
    target_compile_definitions(SpectrumPresetFeatures PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumRtaResponse
        PRODUCT_NAME "Spectrum RTA Response"
    )
    target_sources(SpectrumRtaResponse PRIVATE tests/rta_response.cpp)
    target_link_libraries(SpectrumRtaResponse PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumRtaResponse PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128)
    target_compile_definitions(SpectrumRtaResponse PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumRtaRender
        PRODUCT_NAME "Spectrum RTA Render"
    )
    target_sources(SpectrumRtaRender PRIVATE tests/rta_render.cpp)
    target_link_libraries(SpectrumRtaRender PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumRtaRender PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128)
    target_compile_definitions(SpectrumRtaRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumAnalyzerMeasure
        PRODUCT_NAME "Spectrum Analyzer Measure"
    )
    target_sources(SpectrumAnalyzerMeasure PRIVATE tests/analyzer_measure.cpp)
    target_link_libraries(SpectrumAnalyzerMeasure PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    target_include_directories(SpectrumAnalyzerMeasure PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128 third_party/libebur128/queue)
    target_compile_definitions(SpectrumAnalyzerMeasure PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumMeteringReference
        PRODUCT_NAME "Spectrum Metering Reference"
    )
    target_sources(SpectrumMeteringReference PRIVATE tests/metering_reference.cpp)
    target_link_libraries(SpectrumMeteringReference PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics juce::juce_gui_extra juce::juce_dsp PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    target_include_directories(SpectrumMeteringReference PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode)
    target_compile_definitions(SpectrumMeteringReference PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_VST=0 JUCE_PLUGINHOST_AU=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        ToneCalibrationTest
        PRODUCT_NAME "Tone Calibration Test"
    )
    target_sources(ToneCalibrationTest PRIVATE tests/tone_calibration_test.cpp)
    target_link_libraries(ToneCalibrationTest PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(ToneCalibrationTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128 third_party/libebur128/queue)
    target_compile_definitions(ToneCalibrationTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        TiltConventionTest
        PRODUCT_NAME "Tilt Convention Test"
    )
    target_sources(TiltConventionTest PRIVATE tests/tilt_convention_test.cpp)
    target_link_libraries(TiltConventionTest PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    target_include_directories(TiltConventionTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128 third_party/libebur128/queue)
    target_compile_definitions(TiltConventionTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VECT3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumReferenceEdit
        PRODUCT_NAME "Spectrum Reference Edit"
    )
    target_sources(SpectrumReferenceEdit PRIVATE tests/reference_edit.cpp)
    target_link_libraries(SpectrumReferenceEdit PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumReferenceEdit PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128 third_party/libebur128/queue)
    target_compile_definitions(SpectrumReferenceEdit PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        SpectrumReferenceLive
        PRODUCT_NAME "Spectrum Reference Live"
    )
    target_sources(SpectrumReferenceLive PRIVATE tests/reference_live.cpp)
    target_link_libraries(SpectrumReferenceLive PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumReferenceLive PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128 third_party/libebur128/queue)
    target_compile_definitions(SpectrumReferenceLive PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)

    juce_add_console_app(
        TestFFTDirect
        PRODUCT_NAME "Test FFT Direct"
    )
    target_sources(TestFFTDirect PRIVATE tests/test_fft_direct.cpp)
    target_link_libraries(TestFFTDirect PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(TestFFTDirect PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode)
    target_compile_definitions(TestFFTDirect PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)


    juce_add_console_app(
        SpectrumMovingRmsTest
        PRODUCT_NAME "Spectrum Moving RMS Test"
    )
    target_sources(SpectrumMovingRmsTest PRIVATE tests/moving_rms.cpp)
    target_link_libraries(SpectrumMovingRmsTest PRIVATE UltimateReference juce::juce_audio_utils juce::juce_dsp)
    target_include_directories(SpectrumMovingRmsTest PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/UltimateReference_artefacts/JuceLibraryCode third_party/libebur128)
    target_compile_definitions(SpectrumMovingRmsTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 _USE_MATH_DEFINES)
endif()
