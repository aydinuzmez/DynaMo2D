# Hash the large instrumented executable at every provenance boundary without
# spending the native fixture budget in CMake's slower SHA-256 implementation.
function(ffd_executable_sha256 output)
    execute_process(COMMAND "${PYTHON}" -c
        "import hashlib, sys
digest = hashlib.sha256()
with open(sys.argv[1], 'rb') as executable:
    for block in iter(lambda: executable.read(1024 * 1024), b''):
        digest.update(block)
print(digest.hexdigest())"
        "${PROGRAM}" RESULT_VARIABLE result OUTPUT_VARIABLE hash ERROR_VARIABLE diagnostics
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(LENGTH "${hash}" hash_length)
    if(NOT result STREQUAL "0" OR NOT hash_length EQUAL 64 OR NOT hash MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "Could not hash the FFD test executable (${result}): ${diagnostics}")
    endif()
    set("${output}" "${hash}" PARENT_SCOPE)
endfunction()

string(RANDOM LENGTH 12 suffix)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/mesh-smoke-${suffix}")
set(ENV{QT_FORCE_STDERR_LOGGING} "1")
set(ENV{PYTHONDONTWRITEBYTECODE} "1")
execute_process(COMMAND "${PYTHON}" "${GENERATOR}" "${HEADLESS}" "${fixture}" --external-weights
    RESULT_VARIABLE generated OUTPUT_VARIABLE generation ERROR_VARIABLE errors TIMEOUT 20)
if(BEACON_REFERENCE_ONLY)
    if(NOT generated STREQUAL "0")
        message(FATAL_ERROR "Could not generate Beacon: ${generation}${errors}")
    endif()
    set(ENV{DYNAMO_TRACE_CAPTURE} "1")
    foreach(backend IN ITEMS metal cpu)
        set(options)
        if(backend STREQUAL "cpu")
            list(APPEND options --cpu-deformation)
        endif()
        set(directory "${fixture}/deformation")
        set(artifact "${directory}/Beacon-reference-${backend}.dynamo")
        execute_process(COMMAND "${PROGRAM}" --project "${directory}/DynaMo Deformation.dynamo" --character Beacon
            --gpu-beacon-reference-smoke --ffd-export "${artifact}" ${options}
            RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 20)
        set(log "${output}${diagnostics}")
        file(WRITE "${directory}/reference-${backend}.log" "${log}")
        if(NOT result STREQUAL "0" OR NOT EXISTS "${artifact}" OR NOT EXISTS "${artifact}.oracle" OR
           NOT log MATCHES "Beacon reference workflow saved PID ([0-9]+)")
            message(FATAL_ERROR "Beacon ${backend} producer failed (${result}): ${log}")
        endif()
        set(producer_pid "${CMAKE_MATCH_1}")
        file(SHA256 "${artifact}" expected)
        file(SHA256 "${artifact}.oracle" expected_oracle)
        ffd_executable_sha256(expected_executable)
        execute_process(COMMAND "${PROGRAM}" --project "${artifact}" --character Beacon
            --gpu-beacon-reference-smoke --beacon-cold-reopen ${options}
            RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 20)
        set(log "${output}${diagnostics}")
        file(WRITE "${directory}/reference-${backend}-cold.log" "${log}")
        if(NOT result STREQUAL "0" OR NOT log MATCHES "Beacon reference cold reopen verified PID ([0-9]+)")
            message(FATAL_ERROR "Beacon ${backend} cold reopen failed (${result}): ${log}")
        endif()
        set(consumer_pid "${CMAKE_MATCH_1}")
        file(SHA256 "${artifact}" actual)
        file(SHA256 "${artifact}.oracle" actual_oracle)
        ffd_executable_sha256(actual_executable)
        if(producer_pid STREQUAL consumer_pid OR NOT expected STREQUAL actual OR
           NOT expected_oracle STREQUAL actual_oracle OR NOT expected_executable STREQUAL actual_executable)
            message(FATAL_ERROR "Beacon ${backend} cold reopen provenance mismatch")
        endif()
        message(STATUS "Beacon ${backend} verified: producer ${producer_pid}, consumer ${consumer_pid}, artifact ${expected}")
    endforeach()
    return()
endif()
if(STACK_CONTROLS_ONLY OR NESTED_WARP_ONLY OR WEIGHT_BINDING_ONLY OR WEIGHT_CLEANUP_ONLY OR FFD_STAGE_ONE_ONLY OR FFD_PLAYBACK_ONLY)
    if(STACK_CONTROLS_ONLY)
        set(mode --gpu-stack-controls-smoke)
        set(marker "Native Deformer Stack selected stages open the corresponding viewport controls")
    elseif(NESTED_WARP_ONLY)
        set(mode --gpu-nested-warp-smoke)
        set(marker "Native nested Warp multi-control viewport edit and atomic history verified")
    elseif(WEIGHT_CLEANUP_ONLY)
        set(mode --gpu-weight-cleanup-smoke)
        set(marker "Native PRO-042 multi-row cleanup ownership preview and history verified")
    elseif(FFD_PLAYBACK_ONLY)
        set(ENV{DYNAMO_TRACE_CAPTURE} "1")
        set(mode --gpu-ffd-foldover-playback-smoke)
        set(marker "Native FFD foldover playback presented normal, inverted and collapsed states")
    elseif(FFD_STAGE_ONE_ONLY)
        set(ENV{DYNAMO_TRACE_CAPTURE} "1")
        set(mode --gpu-ffd-stage-one-smoke)
        set(marker "Native FFD Stage 1 reflected viewport translation and manual/auto key history verified")
    else()
        set(mode --gpu-weight-binding-smoke)
        set(marker "Native Auto Weights exact ownership rows and Reset to Inherited atomic history verified")
    endif()
    if(NOT generated STREQUAL "0")
        file(REMOVE_RECURSE "${fixture}")
        message(FATAL_ERROR "Could not generate the deformation demo:\n${generation}${errors}")
    endif()
    foreach(backend IN ITEMS metal cpu)
        set(options)
        if(backend STREQUAL "cpu")
            list(APPEND options --cpu-deformation)
        endif()
        if(FFD_STAGE_ONE_ONLY OR FFD_PLAYBACK_ONLY)
            set(artifact_dir "${CMAKE_CURRENT_BINARY_DIR}/ffd-cold-${suffix}-${backend}")
            file(MAKE_DIRECTORY "${artifact_dir}")
            set(artifact "${artifact_dir}/ffd.dynamo")
            list(APPEND options --ffd-export "${artifact}")
        endif()
        execute_process(COMMAND "${PROGRAM}" --project "${fixture}/deformation/DynaMo Deformation.dynamo"
            --character Beacon ${mode} ${options}
            RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 20)
        set(log "${output}${diagnostics}")
        if(FFD_STAGE_ONE_ONLY OR FFD_PLAYBACK_ONLY)
            file(WRITE "${artifact_dir}/producer.log" "${log}")
        endif()
        if(NOT result STREQUAL "0" OR NOT log MATCHES
            "(^|\n)${marker}(\n|$)")
            file(REMOVE_RECURSE "${fixture}")
            message(FATAL_ERROR "Standalone mesh fixture failed or did not complete (${backend}, ${result}):\n${log}")
        endif()
        if(STACK_CONTROLS_ONLY AND (NOT log MATCHES
           "Native Deformer Stack intermediate framebuffer, posed result and context cleanup verified" OR
           NOT log MATCHES "Native Deformer Stack Setup FFD offsets preserve rest geometry and history" OR
           NOT log MATCHES "Native Deformer Stack Affine parameters and evaluated history verified" OR
           NOT log MATCHES "Native Deformer Stack Warp strength and bypass geometry independently verified" OR
           NOT log MATCHES "Native Deformer Stack shared visible attachment targeting verified" OR
           NOT log MATCHES "Native Deformer Stack implicit stage previews and controls verified without materialization" OR
           NOT log MATCHES "Native Deformer Stack selected child Warp controls verified" OR
           NOT log MATCHES "Native integrated Deformer Stack dock selection, viewport links and atomic properties verified" OR
           NOT log MATCHES "Native Deformer Stack affine add/remove, reorder and terminal rejection verified" OR
           NOT log MATCHES "Native Deformer Stack noncommuting panel reorder geometry and history verified"))
            file(REMOVE_RECURSE "${fixture}")
            message(FATAL_ERROR "Deformer Stack preview verification missing (${backend}):\n${log}")
        endif()
        if(NESTED_WARP_ONLY AND (NOT log MATCHES "Native nested Warp framebuffer indicators over textured mesh verified" OR
           NOT log MATCHES "Native nested Warp isolated enabled-state deformation and history verified"))
            file(REMOVE_RECURSE "${fixture}")
            message(FATAL_ERROR "Nested Warp framebuffer or isolated stage verification missing (${backend}):\n${log}")
        endif()
        if(FFD_STAGE_ONE_ONLY AND (NOT log MATCHES "Mesh smoke workflow callback delivered true" OR
           NOT log MATCHES "Native FFD hard-selection world targets and invalid release verified" OR
           NOT log MATCHES "Native FFD hard-selection registered Undo/Redo, identity, pivot and unstable stack rejection verified" OR
           NOT log MATCHES "Native FFD soft translate weighted viewport and Auto Key verified" OR
           NOT log MATCHES "Native FFD soft rotate and uniform scale weighted targets and history verified" OR
           NOT log MATCHES "Native FFD soft world X/Y scale coordinates and history verified" OR
           NOT log MATCHES "Native FFD foldover diagnostics distinguished reflection, inversion and collapse" OR
           NOT log MATCHES "Native selected FFD Setup Clear and Animate Reset keying and history verified" OR
           NOT log MATCHES "FFD hidden viewport singular mesh edit synchronized panel revision" OR
           NOT log MATCHES "Native FFD Scale hidden viewport Undo panel revision verified" OR
           NOT log MATCHES "Native FFD pose clipboard and cross-clip deform key transfer verified"))
            file(REMOVE_RECURSE "${fixture}")
            message(FATAL_ERROR "FFD viewport workflow callback or acceptance marker missing (${backend}):\n${log}")
        endif()
        if(FFD_PLAYBACK_ONLY AND NOT log MATCHES "Mesh smoke workflow callback delivered true")
            file(REMOVE_RECURSE "${fixture}")
            message(FATAL_ERROR "FFD playback workflow callback missing (${backend}):\n${log}")
        endif()
        message(STATUS "${backend}: ${log}")
        if(FFD_STAGE_ONE_ONLY)
            if(NOT log MATCHES "FFD artifact saved PID ([0-9]+)" OR NOT EXISTS "${artifact}")
                message(FATAL_ERROR "FFD producer did not save the artifact (${backend}): ${log}")
            endif()
            set(producer_pid "${CMAKE_MATCH_1}")
            file(SHA256 "${artifact}" artifact_hash)
            file(SHA256 "${artifact_dir}/ffd.png" texture_hash)
            ffd_executable_sha256(executable_hash)
            message(STATUS "FFD artifact ${artifact} SHA-256 ${artifact_hash}; texture ${texture_hash}; executable ${executable_hash}; producer PID ${producer_pid} exited ${result}")
            # execute_process returned before launching the independent editor.
            set(cold_options)
            if(backend STREQUAL "cpu")
                list(APPEND cold_options --cpu-deformation)
            endif()
            execute_process(COMMAND "${PROGRAM}" --project "${artifact}" ${mode}
                --ffd-cold-reopen ${cold_options}
                RESULT_VARIABLE cold_result OUTPUT_VARIABLE cold_output ERROR_VARIABLE cold_diagnostics TIMEOUT 20)
            set(cold_log "${cold_output}${cold_diagnostics}")
            file(WRITE "${artifact_dir}/cold.log" "${cold_log}")
            if(NOT cold_result STREQUAL "0" OR
               NOT cold_log MATCHES "Mesh smoke workflow callback delivered true" OR
               NOT cold_log MATCHES "FFD cold reopen verified PID ([0-9]+)")
                message(FATAL_ERROR "Cold FFD reopen failed (${backend}, ${cold_result}, artifact ${artifact}):
${cold_log}")
            endif()
            set(consumer_pid "${CMAKE_MATCH_1}")
            file(SHA256 "${artifact}" reopened_hash)
            file(SHA256 "${artifact_dir}/ffd.png" reopened_texture)
            ffd_executable_sha256(reopened_executable)
            if(consumer_pid STREQUAL producer_pid OR NOT reopened_hash STREQUAL artifact_hash OR
               NOT reopened_texture STREQUAL texture_hash OR NOT reopened_executable STREQUAL executable_hash)
                message(FATAL_ERROR "Cold FFD reopen process or artifact provenance mismatch (${backend}):
${cold_log}")
            endif()
            message(STATUS "${backend} cold reopen PID ${consumer_pid} exited ${cold_result}: ${cold_log}")
            set(reopen_pids "${producer_pid}" "${consumer_pid}")
            foreach(variant IN ITEMS "" "-rotate" "-scale")
                set(soft_artifact "${artifact_dir}/ffd-soft${variant}.dynamo")
                file(SHA256 "${soft_artifact}" soft_hash)
                execute_process(COMMAND "${PROGRAM}" --project "${soft_artifact}" ${mode}
                    --ffd-cold-reopen ${cold_options}
                    RESULT_VARIABLE soft_result OUTPUT_VARIABLE soft_output ERROR_VARIABLE soft_diagnostics TIMEOUT 20)
                set(soft_log "${soft_output}${soft_diagnostics}")
                file(WRITE "${artifact_dir}/soft${variant}-cold.log" "${soft_log}")
                if(NOT soft_result STREQUAL "0" OR
                   NOT soft_log MATCHES "Mesh smoke workflow callback delivered true" OR
                   NOT soft_log MATCHES "FFD soft cold reopen verified PID ([0-9]+)")
                    message(FATAL_ERROR "Cold soft FFD reopen failed (${backend}, ${soft_result}, artifact ${soft_artifact}):
    ${soft_log}")
                endif()
                set(soft_pid "${CMAKE_MATCH_1}")
                file(SHA256 "${soft_artifact}" reopened_soft_hash)
                ffd_executable_sha256(soft_executable)
                file(SHA256 "${artifact_dir}/ffd.png" soft_texture)
                list(FIND reopen_pids "${soft_pid}" prior_pid)
                if(NOT prior_pid EQUAL -1 OR
                   NOT soft_hash STREQUAL reopened_soft_hash OR NOT soft_executable STREQUAL executable_hash OR
                   NOT soft_texture STREQUAL texture_hash)
                    message(FATAL_ERROR "Cold soft FFD reopen process or artifact provenance mismatch:
    ${soft_log}")
                endif()
                list(APPEND reopen_pids "${soft_pid}")
                message(STATUS "${backend} soft artifact SHA-256 ${soft_hash}; cold PID ${soft_pid} exited ${soft_result}: ${soft_log}")
            endforeach()
            foreach(variant IN ITEMS transfer reset)
                set(transfer_artifact "${artifact_dir}/ffd-${variant}.dynamo")
                file(SHA256 "${transfer_artifact}" transfer_hash)
                execute_process(COMMAND "${PROGRAM}" --project "${transfer_artifact}" ${mode}
                    --ffd-cold-reopen ${cold_options}
                    RESULT_VARIABLE transfer_result OUTPUT_VARIABLE transfer_output
                    ERROR_VARIABLE transfer_diagnostics TIMEOUT 20)
                set(transfer_log "${transfer_output}${transfer_diagnostics}")
                file(WRITE "${artifact_dir}/${variant}-cold.log" "${transfer_log}")
                if(NOT transfer_result STREQUAL "0" OR
                   NOT transfer_log MATCHES "Mesh smoke workflow callback delivered true" OR
                   NOT transfer_log MATCHES "FFD ${variant} cold reopen verified PID ([0-9]+)")
                    message(FATAL_ERROR "Cold FFD ${variant} reopen failed (${backend}, ${transfer_result}):
${transfer_log}")
                endif()
                set(transfer_pid "${CMAKE_MATCH_1}")
                list(FIND reopen_pids "${transfer_pid}" prior_transfer_pid)
                file(SHA256 "${transfer_artifact}" reopened_transfer_hash)
                ffd_executable_sha256(transfer_executable)
                file(SHA256 "${artifact_dir}/ffd.png" transfer_texture)
                if(NOT prior_transfer_pid EQUAL -1 OR NOT transfer_hash STREQUAL reopened_transfer_hash OR
                   NOT transfer_executable STREQUAL executable_hash OR NOT transfer_texture STREQUAL texture_hash)
                    message(FATAL_ERROR "Cold FFD ${variant} artifact provenance mismatch:
${transfer_log}")
                endif()
                message(STATUS "${backend} ${variant} artifact SHA-256 ${transfer_hash}; cold PID ${transfer_pid} exited ${transfer_result}: ${transfer_log}")
                list(APPEND reopen_pids "${transfer_pid}")
            endforeach()
        endif()
    endforeach()
    file(REMOVE_RECURSE "${fixture}")
    return()
endif()
if(FIRST_FRAME_ONLY)
    if(NOT generated STREQUAL "0")
        message(FATAL_ERROR "Could not generate the deformation demo:\n${generation}${errors}")
    endif()
    set(ENV{DYNAMO_TRACE_CAPTURE} "1")
    set(ENV{DYNAMO_TRACE_FIRST_FRAME} "1")
    foreach(backend IN ITEMS metal-host metal-container cpu-container)
        set(options)
        if(backend MATCHES "^cpu-")
            list(APPEND options --cpu-deformation)
        endif()
        if(backend MATCHES "-container$")
            list(APPEND options --first-frame-hide-container)
        endif()
        execute_process(COMMAND "${PROGRAM}" --project "${fixture}/deformation/DynaMo Deformation.dynamo"
            --character Beacon --gpu-first-frame-recovery-smoke ${options}
            RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 20)
        set(log "${output}${diagnostics}")
        if(NOT result STREQUAL "0")
            message(FATAL_ERROR "First-frame recovery fixture failed (${backend}, ${result}):\n${log}")
        endif()
        foreach(boundary IN ITEMS "First-frame exposure fixture retry skipped"
                                  "First-frame Metal drawable acquired"
                                  "First-frame exposure fixture presented after restoration"
                                  "Mesh smoke workflow callback delivered true"
                                  "First-frame exposure fixture recovered framebuffer true")
            if(NOT log MATCHES "${boundary}")
                message(FATAL_ERROR "Missing first-frame recovery boundary (${backend}): ${boundary}\n${log}")
            endif()
        endforeach()
        message(STATUS "${backend}: ${log}")
    endforeach()
    file(REMOVE_RECURSE "${fixture}")
    return()
endif()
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
    foreach(boundary IN ITEMS "Native weight stroke scope and Escape verified"
                              "Native Weights dock selected-vertex numeric assignment verified"
                              "Native weight stroke tool switch and Qt focus-out cancellation verified"
                              "Native Weights dock active bone change cancelled stroke"
                              "Native Weights dock bone brush parameters modes and lock controls verified"
                              "Native Weights dock automatic weights and inheritance reset verified"
                              "Native Weights dock selected influence inspection verified"
                              "Native Weights dock stale revision rejected without a late write"
                              "Native Weights dock four stroke modes preview commit and history verified"
                              "Native Weights dock Setup Animate refresh verified"
                              "Native Weights dock controlled exposure loss rejected late release"
                              "Native Weights dock attachment selection rejected late release"
                              "Native Weights dock character switch rejected late release"
                              "Native Weights dock document replacement rejected late release and recovered editing"
                              "Native explicit weight copy master disclosure and old external pin without overrides verified"
                              "Native explicit weight copy stable IDs locks and stale contexts verified"
                              "Native explicit weight copy focus loss restored both framebuffer regions and viewport Escape deselected"
                              "Native explicit weight copy dock Escape preserved authored state and a fresh Preview and Apply succeeded"
                              "Native explicit weight copy owner switch cleared framebuffer and disabled Apply with dock open"
                              "Native explicit weight copy scoped framebuffer and shared attachments verified"
                              "Native explicit weight copy character isolation exact history and reopen verified"
                              "Native weight projection rounded mapped point through dock Preview and Apply"
                              "Native weight projection rounded composed translation through dock Preview and Apply"
                              "Native weight projection Preview and Apply matched authored placement and character offset"
                              "Native weight projection invalidated preview after either endpoint alignment changed"
                              "Native weight projection master disclosure and old external pin verified"
                              "Native weight projection owner switch cleared framebuffer and disabled Apply"
                              "Native weight projection scoped framebuffer and shared attachments verified"
                              "Native weight projection focus loss restored both framebuffer regions"
                              "Native weight projection dock Escape preserved state and fresh Preview and Apply succeeded"
                              "Native weight projection isolation history reopen and sparse elision verified"
                              "Native boundary weld dock markers cancellation history reopen and external pins verified"
                              "Native Auto Weights exact ownership rows and Reset to Inherited atomic history verified")
        if(NOT run MATCHES "${boundary}")
            message(FATAL_ERROR "Missing native weight boundary (${path}): ${boundary}\n${run}")
        endif()
        message(STATUS "${path}: ${boundary}")
    endforeach()
    string(REGEX MATCH "Weight input to viewport geometry[^
]*" preview_timing "${run}")
    if(NOT preview_timing)
        message(FATAL_ERROR "Missing weight preview measurement (${path}):
${run}")
    endif()
    message(STATUS "${path}: ${preview_timing}")
    if(DEFINED ENV{DYNAMO_TRACE_CAPTURE})
        string(REGEX MATCHALL "[^\n\r]*(Mesh smoke application state|Mesh smoke presented first frame|Mesh smoke workflow callback delivered|Viewport waiting for drawable|Capture viewport exposure|Reflected shear|Peer playback context|First-frame exposure fixture|First-frame Metal|Mesh window trace|Mesh playback trace|Mesh playback exposure probe)[^\n\r]*" lifecycle "${run}")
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
    NOT "${external_output}${external_diagnostics}" MATCHES "External character weights numeric paint reset undo redo true" OR
    NOT "${external_output}${external_diagnostics}" MATCHES "Native pinned Weights dock numeric auto reset history and deterministic reopen verified" OR
    NOT "${external_output}${external_diagnostics}" MATCHES "Native pinned Weights cleanup selected preview apply stale pin and exact history verified" OR
    NOT "${external_output}${external_diagnostics}" MATCHES "Native pinned Weights cleanup deterministic reopen and inherited row elision verified")
    message(FATAL_ERROR "External character weights smoke failed (${external_result}):
${external_output}${external_diagnostics}")
endif()

foreach(boundary IN ITEMS "Native pinned locked weight stroke matrix and impossible edit verified"
                          "Native pinned weight stroke rejected changed source revision and preserved history"
                          "Native pinned weight stroke rejected replacement with changed topology"
                          "Native pinned weight stroke rejected different source identity at the same revision"
                          "Native explicit weight copy stable IDs locks and stale contexts verified"
                          "Native explicit weight copy focus loss restored both framebuffer regions and viewport Escape deselected"
                          "Native explicit weight copy Previous and Next Selection cleared preview and disabled Apply"
                          "Native explicit weight copy dock Escape preserved authored state and a fresh Preview and Apply succeeded"
                          "Native explicit weight copy rejected same-pin attachment scope change"
                          "Native explicit weight copy changed endpoints stale and missing pins preserved history and source bytes"
                          "Native pinned explicit weight copy retained stable vertex IDs after Apply and framebuffer capture"
                          "Native explicit weight copy character isolation exact history and reopen verified"
                          "Native weight projection rejected same-pin attachment scope change"
                          "Native weight projection stale and missing pins preserved history and source bytes"
                          "Native pinned weight projection retained stable vertex IDs after Apply"
                          "Native weight projection isolation history reopen and sparse elision verified")
    if(NOT external_diagnostics MATCHES "${boundary}")
        message(FATAL_ERROR "Missing pinned weight boundary: ${boundary}\n${external_diagnostics}")
    endif()
    message(STATUS "${boundary}")
endforeach()
string(REGEX MATCH "Pinned locked weights preview commit undo redo position error[^

]*"
    checkpoint_error "${external_diagnostics}")
if(NOT checkpoint_error)
    message(FATAL_ERROR "Missing pinned weight checkpoint comparison:\n${external_diagnostics}")
endif()
message(STATUS "${checkpoint_error}")
string(REGEX MATCH "Pinned non-bind weight oracle and Smooth displacement[^\n\r]*" oracle "${external_diagnostics}")
if(NOT oracle)
    message(FATAL_ERROR "Missing non-bind weight oracle evidence:\n${external_diagnostics}")
endif()
message(STATUS "${oracle}")
string(REGEX MATCHALL "Pinned (visual checkpoints before preview commit undo redo|Weights falloff linear and quartic weight deltas and changed pixels|Weights rendered Animate and restored Setup marker errors)[^\n\r]*"
    visual_checkpoints "${external_diagnostics}")
list(LENGTH visual_checkpoints visual_count)
if(NOT visual_count EQUAL 3)
    message(FATAL_ERROR "Missing pinned visual checkpoints:\n${external_diagnostics}")
endif()
foreach(measurement IN LISTS visual_checkpoints)
    message(STATUS "${measurement}")
endforeach()
string(REGEX MATCH "Pinned Weights dock reopened position error[^

]*" position_error "${external_diagnostics}")
if(NOT position_error)
    message(FATAL_ERROR "Missing pinned reopen position comparison:\n${external_diagnostics}")
endif()
message(STATUS "${position_error}")
string(REGEX MATCHALL "Pinned Weights dock (cursor rim region verified with gold pixels|influence pixel errors)[^

]*"
    feedback "${external_diagnostics}")
list(LENGTH feedback feedback_count)
if(NOT feedback_count EQUAL 2)
    message(FATAL_ERROR "Missing pinned weight framebuffer evidence:\n${external_diagnostics}")
endif()
foreach(measurement IN LISTS feedback)
    message(STATUS "${measurement}")
endforeach()
message(STATUS "Native pinned Weights dock numeric auto reset history and deterministic reopen verified")
message(STATUS "External character weights numeric paint reset undo redo true")

message(STATUS "Native pinned Weights cleanup selected preview apply stale pin and exact history verified")
message(STATUS "Native pinned Weights cleanup deterministic reopen and inherited row elision verified")
