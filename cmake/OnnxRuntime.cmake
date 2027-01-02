# Downloads prebuilt ONNX Runtime (DirectML flavour) at configure time.
# Only headers are needed at build time: the library itself is loaded at
# runtime from the .vst3 bundle (see Source/FissionEngine.cpp), so nothing
# is linked. ORT_RUNTIME_FILES collects "source;dest-name" pairs (the list
# is flattened by CMake) to copy next to the plugin binary after the build.

set(ORT_VERSION "1.22.1" CACHE STRING "ONNX Runtime version to download")
set(DIRECTML_VERSION "1.15.2" CACHE STRING "DirectML redistributable version (Windows GPU builds)")

set(_ort_dl "${CMAKE_BINARY_DIR}/_deps/onnxruntime")

function(_ort_fetch url archive_name out_dir)
    if(NOT EXISTS "${out_dir}/.done")
        message(STATUS "Downloading ${url}")
        file(DOWNLOAD "${url}" "${_ort_dl}/${archive_name}" SHOW_PROGRESS STATUS _st TLS_VERIFY ON)
        list(GET _st 0 _code)
        if(NOT _code EQUAL 0)
            message(FATAL_ERROR "Download failed: ${url} (${_st}). Download it manually and re-run CMake.")
        endif()
        file(MAKE_DIRECTORY "${out_dir}")
        file(ARCHIVE_EXTRACT INPUT "${_ort_dl}/${archive_name}" DESTINATION "${out_dir}")
        file(WRITE "${out_dir}/.done" "")
    endif()
endfunction()

set(ORT_RUNTIME_FILES "")

if(WIN32)
    # NuGet packages are plain zip files. The DirectML package carries the
    # DML-enabled onnxruntime.dll; DirectML.dll comes from its own package.
    set(_dir "${_ort_dl}/ort-dml-${ORT_VERSION}")
    _ort_fetch("https://www.nuget.org/api/v2/package/Microsoft.ML.OnnxRuntime.DirectML/${ORT_VERSION}"
               "ort-dml-${ORT_VERSION}.zip" "${_dir}")
    set(_dml "${_ort_dl}/directml-${DIRECTML_VERSION}")
    _ort_fetch("https://www.nuget.org/api/v2/package/Microsoft.AI.DirectML/${DIRECTML_VERSION}"
               "directml-${DIRECTML_VERSION}.zip" "${_dml}")

    set(ORT_INCLUDE_DIRS "${_dir}/build/native/include")
    list(APPEND ORT_RUNTIME_FILES "${_dir}/runtimes/win-x64/native/onnxruntime.dll;onnxruntime.dll")
    list(APPEND ORT_RUNTIME_FILES "${_dml}/bin/x64-win/DirectML.dll;DirectML.dll")
else()
    message(FATAL_ERROR "Ultimate Reference: the Fission stems engine currently only supports Windows builds (ONNX Runtime DirectML fetch).")
endif()
