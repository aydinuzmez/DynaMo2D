set(ENV{QT_FORCE_STDERR_LOGGING} "1")
execute_process(COMMAND "${PROGRAM}" "--${MODE}" RESULT_VARIABLE result
    OUTPUT_VARIABLE output ERROR_VARIABLE diagnostics TIMEOUT 18)
set(log "${output}${diagnostics}")
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "${MODE} exited with ${result}:\n${log}")
endif()
if(NOT log MATCHES "engine.stopped" OR NOT log MATCHES "shutdown_ns [0-9]+")
    message(FATAL_ERROR "Missing clean shutdown markers:\n${log}")
endif()
if(MODE STREQUAL "gpu-failure-smoke")
    if(NOT log MATCHES "event=gpu.device message=" OR
       NOT log MATCHES "GPU failure reached the viewport error state" OR log MATCHES "Presented")
        message(FATAL_ERROR "Expected device rejection and no frames:\n${log}")
    endif()
elseif(MODE STREQUAL "gpu-loss-smoke")
    if(NOT log MATCHES "gpu.device_lost" OR NOT log MATCHES "Recovered surface after device loss")
        message(FATAL_ERROR "Expected device loss and recovery:
${log}")
    endif()
elseif(MODE MATCHES "^gpu-pixel(-hidden)?-smoke$")
    if(NOT log MATCHES "Pixel blend reference true")
        message(FATAL_ERROR "GPU blend reference did not match:
${log}")
    endif()
    if(MODE STREQUAL "gpu-pixel-hidden-smoke" AND NOT log MATCHES "Pixel readback completed while hidden true")
        message(FATAL_ERROR "The readback did not complete on the hidden viewport:
${log}")
    endif()
elseif(MODE STREQUAL "gpu-outline-smoke")
    if(NOT log MATCHES "Attachment outline geometry and hover history true" OR
       NOT log MATCHES "Native outline pixels true")
        message(FATAL_ERROR "Attachment outline smoke failed:
${log}")
    endif()
elseif(MODE STREQUAL "gpu-multiple-skeletons-smoke")
    if(NOT log MATCHES "Native multiple skeletons, independent origins and hierarchy edits verified" OR
       NOT log MATCHES "event=gpu.adapter backend=")
        message(FATAL_ERROR "Multiple Skeletons authoring or first-presentation evidence is missing:
${log}")
    endif()
elseif(MODE STREQUAL "gpu-rig-control-authoring")
    if(NOT log MATCHES "Native scalar slider preview, additive two-channel pose, keying and history verified" OR
       NOT log MATCHES "Native Driven Parameters bypass, removal, invalid target diagnostics and persistence verified" OR
       NOT log MATCHES "Native Driven Parameters target selection, fan-out, fan-in, cycle rejection and curve preview verified" OR
       NOT log MATCHES "Native Rig Controls paired scalar vector creation, keying and Undo/Redo verified" OR
       NOT log MATCHES "Native Rig Controls Boolean and Discrete Animate Key Edited, Auto Key and Undo/Redo verified" OR
       NOT log MATCHES "Native Rig Controls Animate Value, slider, Key Edited and Auto Key verified" OR
       NOT log MATCHES "Native Rig Controls key indicators follow the playhead, clip and editor mode" OR
       NOT log MATCHES "Native Rig Controls Reset to Setup, Key Edited, Auto Key and Undo/Redo verified" OR
       NOT log MATCHES "Native Rig Controls dock creation, metadata, cancellation and atomic history verified" OR
       NOT log MATCHES "event=gpu.adapter backend=")
        message(FATAL_ERROR "Rig Controls authoring or first-presentation evidence is missing:
${log}")
    endif()
elseif(MODE STREQUAL "gpu-input-smoke")
    if(NOT log MATCHES "Shortcut dispatch and gesture cancellation true" OR
       NOT log MATCHES "Native history descriptions follow Undo and Redo transactions" OR
       NOT log MATCHES "Native viewport framing, flip, flipped picking and overlays verified at DPR")
        message(FATAL_ERROR "Input dispatch or viewport navigation did not pass:
${log}")
    endif()
elseif(MODE STREQUAL "gpu-edit-smoke")
    if(NOT log MATCHES "Preview cancel commit undo redo and PNG true")
        message(FATAL_ERROR "Editing or PNG smoke did not pass:
${log}")
    endif()
elseif(NOT log MATCHES "Presented first frame.*Presented resized frame.*Presented restored frame" OR
       log MATCHES "level=error event=gpu")
    message(FATAL_ERROR "Expected three successful presentations with no GPU errors:\n${log}")
endif()
message(STATUS "${log}")
