string(RANDOM LENGTH 12 suffix)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/rig-smoke-${suffix}")
set(ENV{QT_FORCE_STDERR_LOGGING} "1")
execute_process(COMMAND "${PYTHON}" "${GENERATOR}" "${HEADLESS}" "${fixture}"
    RESULT_VARIABLE generated OUTPUT_VARIABLE generation ERROR_VARIABLE generation_errors TIMEOUT 12)
if(generated STREQUAL "0")
    execute_process(COMMAND "${PROGRAM}" --project "${fixture}/Beacon.rig.json" --gpu-rig-smoke
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 24)
endif()
file(REMOVE_RECURSE "${fixture}")
if(NOT generated STREQUAL "0")
    message(FATAL_ERROR "Could not generate Beacon (${generated}):\n${generation}${generation_errors}")
endif()
set(log "${output}${diagnostics}")
if(NOT result STREQUAL "0" OR NOT log MATCHES "Rig pose reset setup undo safe save reload true"
   OR NOT log MATCHES "engine.stopped")
    message(FATAL_ERROR "Rig smoke failed (${result}):\n${log}")
endif()
message(STATUS "${log}")
