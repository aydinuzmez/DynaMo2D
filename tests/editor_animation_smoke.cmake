string(RANDOM LENGTH 12 suffix)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/animation-smoke-${suffix}")
set(ENV{QT_FORCE_STDERR_LOGGING} "1")
set(ENV{PYTHONDONTWRITEBYTECODE} "1")
execute_process(COMMAND "${PYTHON}" "${GENERATOR}" "${HEADLESS}" "${fixture}"
    RESULT_VARIABLE generated OUTPUT_VARIABLE generation ERROR_VARIABLE errors TIMEOUT 15)
if(generated STREQUAL "0")
    execute_process(COMMAND "${PROGRAM}" --project "${fixture}/relocated/DynaMo Animation.dynamo"
        --character Surveyor --gpu-animation-smoke RESULT_VARIABLE result
        OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 24)
endif()
file(REMOVE_RECURSE "${fixture}")
if(NOT generated STREQUAL "0")
    message(FATAL_ERROR "Could not generate the demo:\n${generation}${errors}")
endif()
set(log "${output}${diagnostics}")
if(NOT result STREQUAL "0" OR NOT log MATCHES "Animation timeline drag undo and frame shortcuts true")
    message(FATAL_ERROR "Animation smoke failed (${result}):\n${log}")
endif()
