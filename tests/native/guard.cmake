# Never start a real seat: explicit rejection before seat/device acquisition,
# and the default path must not silently become native without a parent.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env WAYLAND_DISPLAY=guard-not-a-socket
    "${RIFT}" --native RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 1 OR NOT err MATCHES "local text VT|native unavailable" OR NOT out STREQUAL "")
    message(FATAL_ERROR "graphical guard: ${result} ${out} ${err}")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=WAYLAND_DISPLAY --unset=WAYLAND_SOCKET
    "${RIFT}" RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 1 OR NOT err MATCHES "existing Wayland desktop" OR NOT out STREQUAL "")
    message(FATAL_ERROR "default nested guard: ${result} ${out} ${err}")
endif()
