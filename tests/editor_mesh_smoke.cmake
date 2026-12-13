string(RANDOM LENGTH 12 suffix)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/mesh-smoke-${suffix}")
set(ENV{QT_FORCE_STDERR_LOGGING} "1")
set(ENV{PYTHONDONTWRITEBYTECODE} "1")
execute_process(COMMAND "${PYTHON}" "${GENERATOR}" "${HEADLESS}" "${fixture}" --external-weights
    RESULT_VARIABLE generated OUTPUT_VARIABLE generation ERROR_VARIABLE errors TIMEOUT 20)
if(generated STREQUAL "0")
    execute_process(COMMAND "${PROGRAM}" --project "${fixture}/deformation/DynaMo Deformation.dynamo"
        --character Beacon --gpu-mesh-smoke RESULT_VARIABLE result
        OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 24)
endif()
if(generated STREQUAL "0" AND result STREQUAL "0")
    execute_process(COMMAND "${PROGRAM}" --project "${fixture}/deformation/DynaMo Deformation.dynamo"
        --character Beacon --gpu-mesh-smoke --cpu-deformation RESULT_VARIABLE cpu_result
        OUTPUT_VARIABLE cpu_output ERROR_VARIABLE cpu_diagnostics TIMEOUT 20)
endif()
if(generated STREQUAL "0" AND result STREQUAL "0" AND cpu_result STREQUAL "0")
    execute_process(COMMAND "${PROGRAM}" --project "${fixture}/deformation/External Weights.dynamo"
        --character "External Beacon" --gpu-external-weight-smoke RESULT_VARIABLE external_result
        OUTPUT_VARIABLE external_output ERROR_VARIABLE external_diagnostics TIMEOUT 15)
endif()
file(REMOVE_RECURSE "${fixture}")
if(NOT generated STREQUAL "0")
    message(FATAL_ERROR "Could not generate the deformation demo:\n${generation}${errors}")
endif()
set(log "${output}${diagnostics}")
if(NOT result STREQUAL "0" OR NOT log MATCHES "Mesh weight stroke cancellation undo redo true")
    message(FATAL_ERROR "Mesh editing smoke failed (${result}):\n${log}")
endif()

if(NOT cpu_result STREQUAL "0" OR NOT "${cpu_output}${cpu_diagnostics}" MATCHES "Mesh weight stroke cancellation undo redo true")
    message(FATAL_ERROR "CPU mesh fallback smoke failed (${cpu_result}):\n${cpu_output}${cpu_diagnostics}")
endif()

foreach(path IN ITEMS production cpu)
    if(path STREQUAL "production")
        set(run "${log}")
    else()
        set(run "${cpu_output}${cpu_diagnostics}")
    endif()
    string(REGEX MATCH "Weight input to viewport geometry[^
]*" preview_timing "${run}")
    if(NOT preview_timing)
        message(FATAL_ERROR "Missing weight preview measurement (${path}):
${run}")
    endif()
    message(STATUS "${path}: ${preview_timing}")
    if(DEFINED ENV{DYNAMO_TRACE_CAPTURE})
        string(REGEX MATCHALL "[^\n\r]*(Mesh smoke application state|Mesh smoke presented first frame|Mesh smoke workflow callback delivered|Viewport waiting for drawable|Capture viewport exposure|Reflected shear|Peer playback context)[^\n\r]*" lifecycle "${run}")
        foreach(event IN LISTS lifecycle)
            message(STATUS "${path}: ${event}")
        endforeach()
    endif()
    string(REGEX MATCHALL "0[123]-(vertex|edge|warp) [^

]+" direct_timing "${run}")
    foreach(sample IN LISTS direct_timing)
        message(STATUS "${path}: ${sample}")
    endforeach()
endforeach()

if(NOT external_result STREQUAL "0" OR
    NOT "${external_output}${external_diagnostics}" MATCHES "External character weights numeric paint reset undo redo true")
    message(FATAL_ERROR "External character weights smoke failed (${external_result}):
${external_output}${external_diagnostics}")
endif()
