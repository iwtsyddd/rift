execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET "${RIFT}" --version
    RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT status STREQUAL "0" OR NOT output STREQUAL "rift ${VERSION}\n" OR NOT error STREQUAL "")
    message(FATAL_ERROR "Unexpected version result: status=${status}, stdout=[${output}], stderr=[${error}]")
endif()
