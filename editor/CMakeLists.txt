find_package(Qt6 6.10 CONFIG REQUIRED COMPONENTS Widgets)
find_package(Dawn CONFIG REQUIRED)

add_library(foundation_renderer STATIC ../engine/renderer/scene_renderer.cpp ../engine/renderer/gpu_scene.cpp ../engine/renderer/gpu_deformation.cpp ../engine/renderer/atlas.cpp)
target_include_directories(foundation_renderer PUBLIC ../engine)
target_link_libraries(foundation_renderer PUBLIC dawn::webgpu_dawn foundation_render_scene foundation_png)
foundation_target(foundation_renderer)

qt6_add_executable(foundation_editor WIN32 MACOSX_BUNDLE application/main.cpp application/project_bar.cpp application/command_search.cpp application/animation_panel.cpp application/mesh_editor.cpp application/workspaces.cpp application/tool_strip.cpp application/animation_bar.cpp application/weight_fix_bar.cpp application/image_trace_bar.cpp application/uv_panel.cpp application/pick_bar.cpp application/transform_values.cpp application/hierarchy_icons.cpp application/property_rows.cpp application/ordered_list.cpp application/character_sections.cpp application/key_section.cpp application/event_section.cpp application/slot_section.cpp application/property_picker.cpp application/settings_bar.cpp application/inline_prompt.cpp application/point_editor.cpp application/response_editor.cpp application/editor_style.cpp application/shortcut_settings.cpp input/input.cpp input/command_catalog.cpp viewport/viewport.cpp viewport/viewport_deformation.cpp viewport/viewport_point_weights.cpp viewport/viewport_outline.cpp viewport/viewport_scene.cpp)
qt_import_plugins(foundation_editor INCLUDE Qt6::QMinimalIntegrationPlugin)
if(FOUNDATION_TESTS)
    add_executable(foundation_atlas_tests ../tests/atlas_tests.cpp)
    target_link_libraries(foundation_atlas_tests PRIVATE foundation_renderer)
    foundation_target(foundation_atlas_tests)
    add_test(NAME renderer.atlas COMMAND foundation_atlas_tests)
    set_tests_properties(renderer.atlas PROPERTIES LABELS background)
endif()

if(FOUNDATION_TESTS)
    add_test(NAME editor.workspaces COMMAND foundation_editor --workspace-smoke)
    set_tests_properties(editor.workspaces PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE)
    if(FOUNDATION_SANITIZERS)
        set_tests_properties(editor.workspaces PROPERTIES
            ENVIRONMENT_MODIFICATION "DYNAMO_MEASURE_MODE_SWITCH=unset:")
    endif()
endif()
if(FOUNDATION_TESTS AND APPLE AND TARGET foundation_format)
    # Steps of editor.workspaces that work without a window, one test each. project-bar needs the native menu bar,
    # panels the native font sizes and target-turn a viewport on the screen, so only editor.workspaces covers them.
    foreach(step workspaces hierarchy-folders setup-preview first-bone row-controls inspector bone-creation property-editors
            shortcut-settings recovery stack-and-drives modes mode-policy views mode-tree contextual-inspector
            transform-strip rig-feedback)
        add_test(NAME editor.step.${step} COMMAND foundation_editor --workspace-smoke --windowless --steps ${step})
        # Each test has its own settings, so it neither reads nor changes those of the installed editor.
        set(step_home "${CMAKE_CURRENT_BINARY_DIR}/step-homes/${step}")
        file(MAKE_DIRECTORY "${step_home}/Library/Preferences")
        set_tests_properties(editor.step.${step} PROPERTIES TIMEOUT 25 LABELS "gpu;background"
            ENVIRONMENT "CFFIXED_USER_HOME=${step_home};CFPREFERENCES_AVOID_DAEMON=1;HOME=${step_home}")
        list(APPEND windowless_steps editor.step.${step})
    endforeach()
endif()
if(FOUNDATION_TESTS AND TARGET foundation_format)
    add_test(NAME editor.selection-groups COMMAND foundation_editor --selection-groups-smoke)
    set_tests_properties(editor.selection-groups PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE LABELS gpu)
    add_test(NAME editor.preferences COMMAND foundation_editor --preferences-smoke)
    set_tests_properties(editor.preferences PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS gpu)
    add_test(NAME editor.welcome COMMAND foundation_editor --welcome-smoke)
    set_tests_properties(editor.welcome PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE LABELS gpu)
    add_test(NAME editor.diagnostics COMMAND foundation_editor --diagnostics-smoke)
    set_tests_properties(editor.diagnostics PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE LABELS gpu)
    add_test(NAME editor.constraint-authoring COMMAND foundation_editor --constraint-authoring-smoke)
    set_tests_properties(editor.constraint-authoring PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE)
    add_test(NAME editor.attachment-authoring COMMAND foundation_editor --attachment-authoring-smoke)
    set_tests_properties(editor.attachment-authoring PROPERTIES TIMEOUT 45 RUN_SERIAL TRUE)
    add_test(NAME editor.runtime-preview COMMAND foundation_editor --runtime-preview-smoke)
    set_tests_properties(editor.runtime-preview PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.runtime-export COMMAND foundation_editor --runtime-export-smoke)
    set_tests_properties(editor.runtime-export PROPERTIES TIMEOUT 25 LABELS background)
    add_test(NAME editor.agent-panel COMMAND foundation_editor --agent-panel-smoke)
    set_tests_properties(editor.agent-panel PROPERTIES TIMEOUT 25 LABELS background)
    add_test(NAME editor.motion-path COMMAND foundation_editor --motion-path-smoke)
    set_tests_properties(editor.motion-path PROPERTIES TIMEOUT 25 LABELS background)
    if(WIN32)
        # These run without a window. Qt cannot find its minimal plugin beside the program and would wait in an error window.
        set_tests_properties(editor.runtime-export editor.agent-panel editor.motion-path PROPERTIES ENVIRONMENT
            "QT_FORCE_STDERR_LOGGING=1;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QMinimalIntegrationPlugin>")
    endif()
    if(APPLE)
        # No window is shown, and the process does not become a foreground application.
        add_test(NAME editor.metal-layer COMMAND foundation_editor --metal-layer-smoke)
        set_tests_properties(editor.metal-layer PROPERTIES TIMEOUT 25 LABELS background
                             ENVIRONMENT "QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM=1")
    endif()
    add_test(NAME editor.png-export COMMAND foundation_editor --gpu-png-export-smoke)
    set_tests_properties(editor.png-export PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS "gpu;native")
    if(TARGET foundation_python)
        add_test(NAME editor.python-console COMMAND foundation_editor --python-console-smoke)
        set_tests_properties(editor.python-console PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS "gpu;native")
    endif()
    add_test(NAME editor.psd-import COMMAND foundation_editor --psd-import-smoke)
    set_tests_properties(editor.psd-import PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS native)
    add_test(NAME editor.atlas-export COMMAND foundation_editor --atlas-export-smoke)
    set_tests_properties(editor.atlas-export PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS native)
    add_test(NAME editor.project-merge COMMAND foundation_editor --project-merge-smoke)
    set_tests_properties(editor.project-merge PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS native)
    if(WIN32)
        # Match editor.input: use the pinned platform plugin for the current configuration.
        set_tests_properties(editor.project-merge editor.atlas-export editor.psd-import editor.runtime-preview PROPERTIES ENVIRONMENT
            "QT_FORCE_STDERR_LOGGING=1;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QWindowsIntegrationPlugin>")
    endif()
    if(APPLE)
        # Overwrite freed memory, so that a use of deleted objects while the editor closes fails here too.
        set_tests_properties(editor.project-merge editor.atlas-export editor.psd-import PROPERTIES ENVIRONMENT
            "MallocScribble=1;MallocPreScribble=1")
    endif()
    add_test(NAME editor.audio-reference COMMAND foundation_editor --gpu-audio-smoke)
    set_tests_properties(editor.audio-reference PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.bone-transfer COMMAND foundation_editor --gpu-bone-transfer-smoke)
    set_tests_properties(editor.bone-transfer PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.linked-mesh COMMAND foundation_editor --gpu-linked-mesh-smoke)
    set_tests_properties(editor.linked-mesh PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.image-sequence COMMAND foundation_editor --gpu-image-sequence-smoke)
    set_tests_properties(editor.image-sequence PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.slot-secondary-tint COMMAND foundation_editor --gpu-slot-tint-smoke)
    set_tests_properties(editor.slot-secondary-tint PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.bone-inspector COMMAND foundation_editor --gpu-bone-inspector-smoke)
    set_tests_properties(editor.bone-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.constraint-inspector COMMAND foundation_editor --gpu-constraint-inspector-smoke)
    set_tests_properties(editor.constraint-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.image-inspector COMMAND foundation_editor --gpu-image-inspector-smoke)
    set_tests_properties(editor.image-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.skin-inspector COMMAND foundation_editor --gpu-skin-inspector-smoke)
    set_tests_properties(editor.skin-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.character-inspector COMMAND foundation_editor --gpu-character-inspector-smoke)
    set_tests_properties(editor.character-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.deform-inspector COMMAND foundation_editor --gpu-deform-inspector-smoke)
    set_tests_properties(editor.deform-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.shape-inspector COMMAND foundation_editor --gpu-shape-inspector-smoke)
    set_tests_properties(editor.shape-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.slot-inspector COMMAND foundation_editor --gpu-slot-inspector-smoke)
    set_tests_properties(editor.slot-inspector PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.draw-order-group COMMAND foundation_editor --gpu-draw-order-group-smoke)
    set_tests_properties(editor.draw-order-group PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.reference-image COMMAND foundation_editor --gpu-reference-image-smoke)
    set_tests_properties(editor.reference-image PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.clipping-attachment COMMAND foundation_editor --gpu-clipping-smoke)
    set_tests_properties(editor.clipping-attachment PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.physics-constraint COMMAND foundation_editor --gpu-physics-constraint-smoke)
    set_tests_properties(editor.physics-constraint PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.path-constraint COMMAND foundation_editor --gpu-path-constraint-smoke)
    set_tests_properties(editor.path-constraint PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.path-attachment COMMAND foundation_editor --gpu-path-attachment-smoke)
    set_tests_properties(editor.path-attachment PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.skin-membership COMMAND foundation_editor --gpu-skin-membership-smoke)
    set_tests_properties(editor.skin-membership PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.hitbox-attachment COMMAND foundation_editor --gpu-hitbox-smoke)
    set_tests_properties(editor.hitbox-attachment PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
    add_test(NAME editor.point-attachment COMMAND foundation_editor --gpu-point-attachment-smoke)
    set_tests_properties(editor.point-attachment PROPERTIES TIMEOUT 30 RUN_SERIAL TRUE LABELS "gpu;native")
endif()
if(TARGET foundation_python)
    target_link_libraries(foundation_editor PRIVATE foundation_python)
endif()
target_link_libraries(foundation_editor PRIVATE foundation_core foundation_renderer Qt6::Widgets)
foundation_target(foundation_editor)
target_compile_definitions(foundation_editor PRIVATE QT_NO_KEYWORDS)
if(TARGET foundation_format)
    target_sources(foundation_editor PRIVATE application/clip_reducer.cpp application/runtime_preview.cpp application/agent_panel.cpp application/agent_link.cpp application/skill_section.cpp application/agent_panel_smoke.cpp viewport/motion_path_smoke.cpp)
    target_link_libraries(foundation_editor PRIVATE foundation_format foundation_mcp)
    target_compile_definitions(foundation_editor PRIVATE FOUNDATION_VIEWPORT_FORMAT)
endif()
set(DYNAMO_BRANDING_DIR "${PROJECT_SOURCE_DIR}/assets/branding")
qt_add_resources(foundation_editor dynamo_branding
    PREFIX "/branding"
    BASE "${DYNAMO_BRANDING_DIR}/web"
    FILES "${DYNAMO_BRANDING_DIR}/web/dynamo-256.png")

set_target_properties(foundation_editor PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "DynaMo"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.dynamo2d.editor"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
if(APPLE)
    enable_language(OBJCXX)
    set_target_properties(foundation_editor PROPERTIES OBJCXX_STANDARD 23 OBJCXX_STANDARD_REQUIRED ON)
    set(DYNAMO_MAC_ICON "${DYNAMO_BRANDING_DIR}/desktop/DynaMo.icns")
    set_source_files_properties("${DYNAMO_MAC_ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(foundation_editor PROPERTIES
        MACOSX_BUNDLE_ICON_FILE "DynaMo.icns"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/platform/DynaMoInfo.plist.in")
    target_sources(foundation_editor PRIVATE viewport/surface_macos.mm application/dock_reopen_macos.mm application/application_menu_macos.mm "${DYNAMO_MAC_ICON}")
    target_link_libraries(foundation_editor PRIVATE "-framework QuartzCore" "-framework AppKit" "-framework AudioToolbox")
elseif(WIN32)
    enable_language(RC)
    set(DYNAMO_WINDOWS_ICON "${DYNAMO_BRANDING_DIR}/desktop/dynamo.ico")
    configure_file(platform/dynamo-icon.rc.in "${CMAKE_CURRENT_BINARY_DIR}/dynamo-icon.rc" @ONLY)
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/dynamo-icon.rc"
        PROPERTIES OBJECT_DEPENDS "${DYNAMO_WINDOWS_ICON}")
    add_library(dynamo_windows_icon OBJECT "${CMAKE_CURRENT_BINARY_DIR}/dynamo-icon.rc")
    set_target_properties(dynamo_windows_icon PROPERTIES LINKER_LANGUAGE CXX)
    target_sources(foundation_editor PRIVATE viewport/surface_windows.cpp $<TARGET_OBJECTS:dynamo_windows_icon>)
    target_link_libraries(foundation_editor PRIVATE user32 winmm)
    if(MSVC)
        # These editor translation units exceed the standard COFF section limit.
        set_property(SOURCE application/main.cpp application/animation_panel.cpp
            viewport/viewport_deformation.cpp
            APPEND PROPERTY COMPILE_OPTIONS /bigobj)
    endif()
else()
    message(FATAL_ERROR "The editor requires a macOS or Windows surface adapter.")
endif()

if(FOUNDATION_GPU_TESTS)
    add_test(NAME editor.authoring-context COMMAND foundation_editor --authoring-context-smoke)
    set_tests_properties(editor.authoring-context PROPERTIES TIMEOUT 25 RUN_SERIAL TRUE LABELS "gpu;native")
    add_executable(foundation_gpu_deformation_test ../tests/gpu_deformation_smoke.cpp)
    target_link_libraries(foundation_gpu_deformation_test PRIVATE foundation_renderer)
    foundation_target(foundation_gpu_deformation_test)
    add_test(NAME editor.gpu-deformation COMMAND foundation_gpu_deformation_test)
    set_tests_properties(editor.gpu-deformation PROPERTIES RUN_SERIAL TRUE LABELS "gpu;background" TIMEOUT 20)
    foreach(mode gpu-smoke gpu-failure-smoke gpu-loss-smoke gpu-pixel-smoke gpu-pixel-hidden-smoke gpu-edit-smoke gpu-input-smoke gpu-outline-smoke gpu-multiple-skeletons-smoke)
        add_test(NAME editor.${mode}
            COMMAND "${CMAKE_COMMAND}" -DPROGRAM=$<TARGET_FILE:foundation_editor>
                -DMODE=${mode} -P "${PROJECT_SOURCE_DIR}/tests/editor_smoke.cmake")
        set_tests_properties(editor.${mode} PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 20)
    endforeach()
endif()

if(FOUNDATION_GPU_TESTS AND TARGET foundation_format)
    add_test(NAME editor.gpu-rig-control-authoring
        COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
            -DMODE=gpu-rig-control-authoring -P "${PROJECT_SOURCE_DIR}/tests/editor_smoke.cmake")
    set_tests_properties(editor.gpu-rig-control-authoring PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 20)
endif()

if(FOUNDATION_GPU_TESTS AND TARGET foundation_format AND TARGET foundation_headless)
    find_program(FOUNDATION_DEMO_PYTHON python3)
    if(FOUNDATION_DEMO_PYTHON)
        add_test(NAME editor.gpu-rig-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_rig_demo.py"
                -P "${PROJECT_SOURCE_DIR}/tests/editor_rig_smoke.cmake")
        add_test(NAME editor.gpu-beacon-reference-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DBEACON_REFERENCE_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-beacon-reference-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-mesh-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py"
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-mesh-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-stack-controls-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DSTACK_CONTROLS_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-stack-controls-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-nested-warp-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DNESTED_WARP_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-nested-warp-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-weight-binding-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DWEIGHT_BINDING_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-weight-binding-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-weight-cleanup-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DWEIGHT_CLEANUP_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-weight-cleanup-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-ffd-stage-one-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DFFD_STAGE_ONE_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-ffd-stage-one-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        add_test(NAME editor.gpu-ffd-foldover-playback-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DFFD_PLAYBACK_ONLY=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
        set_tests_properties(editor.gpu-ffd-foldover-playback-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        if(APPLE)
            add_test(NAME editor.gpu-first-frame-recovery
                COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                    "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                    "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DFIRST_FRAME_ONLY=ON
                    -P "${PROJECT_SOURCE_DIR}/tests/editor_mesh_smoke.cmake")
            set_tests_properties(editor.gpu-first-frame-recovery PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 50)
        endif()
        add_test(NAME editor.gpu-viewport-topology
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DDEMO_SCRIPTS=${PROJECT_SOURCE_DIR}/scripts"
                -P "${PROJECT_SOURCE_DIR}/tests/editor_viewport_topology.cmake")
        set_tests_properties(editor.gpu-viewport-topology PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 85)
        add_test(NAME editor.gpu-workspace-restart
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py"
                "-DPREVIOUS_SETTINGS=${PROJECT_SOURCE_DIR}/tests/fixtures/workspace_docks_v2.ini"
                -P "${PROJECT_SOURCE_DIR}/tests/editor_workspace_restart.cmake")
        set_tests_properties(editor.gpu-workspace-restart PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 65)
        if(APPLE AND TARGET foundation_python)
            add_test(NAME editor.gpu-dock-workspaces
                COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                    -DDOCK_WORKSPACES=ON
                    -P "${PROJECT_SOURCE_DIR}/tests/editor_workspace_restart.cmake")
            set_tests_properties(editor.gpu-dock-workspaces PROPERTIES RUN_SERIAL TRUE LABELS "gpu;native" TIMEOUT 45)
        endif()
        add_test(NAME editor.gpu-mode-integration
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_deformation_demo.py" -DINTEGRATION=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_workspace_restart.cmake")
        set_tests_properties(editor.gpu-mode-integration PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 105)
        add_test(NAME editor.gpu-ghosting-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py" -DGHOSTING=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
        set_tests_properties(editor.gpu-ghosting-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        add_test(NAME editor.gpu-mix-preview-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py" -DMIX_PREVIEW=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
        set_tests_properties(editor.gpu-mix-preview-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        add_test(NAME editor.gpu-dopesheet-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py" -DDOPESHEET=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
        set_tests_properties(editor.gpu-dopesheet-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        add_test(NAME editor.gpu-timeline-layout-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py" -DTIMELINE_LAYOUT=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
        set_tests_properties(editor.gpu-timeline-layout-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        add_test(NAME editor.gpu-timeline-keyboard
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py" -DTIMELINE_KEYBOARD=ON
                -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
        set_tests_properties(editor.gpu-timeline-keyboard PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        if(APPLE)
            add_test(NAME editor.gpu-timeline-golden
                COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                    "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                    "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py"
                    "-DTIMELINE_GOLDENS=${PROJECT_SOURCE_DIR}/tests/fixtures/timeline-macos"
                    -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
            set_tests_properties(editor.gpu-timeline-golden PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        endif()
        add_test(NAME editor.gpu-animation-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_animation_demo.py"
                -P "${PROJECT_SOURCE_DIR}/tests/editor_animation_smoke.cmake")
        set_tests_properties(editor.gpu-animation-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 45)
        add_test(NAME editor.gpu-shared-rig-smoke
            COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:foundation_editor>"
                "-DHEADLESS=$<TARGET_FILE:foundation_headless>" "-DPYTHON=${FOUNDATION_DEMO_PYTHON}"
                "-DGENERATOR=${PROJECT_SOURCE_DIR}/scripts/create_shared_rig_demo.py"
                -P "${PROJECT_SOURCE_DIR}/tests/editor_shared_rig_smoke.cmake")
        set_tests_properties(editor.gpu-shared-rig-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 60)
        set_tests_properties(editor.gpu-rig-smoke PROPERTIES RUN_SERIAL TRUE LABELS gpu TIMEOUT 40)
    endif()
endif()

set(dynamo_shortcuts "${PROJECT_SOURCE_DIR}/editor/input/dynamo-default.json")
set_source_files_properties("${dynamo_shortcuts}" PROPERTIES QT_RESOURCE_ALIAS "dynamo-default.json")
qt_add_resources(foundation_editor dynamo_shortcuts PREFIX "/shortcuts" FILES "${dynamo_shortcuts}")
if(FOUNDATION_TESTS)
    find_package(GTest CONFIG REQUIRED)
    add_executable(foundation_input_tests ../tests/input_tests.cpp input/input.cpp)
    target_link_libraries(foundation_input_tests PRIVATE Qt6::Widgets GTest::gtest)
    foundation_target(foundation_input_tests)
    qt_add_resources(foundation_input_tests dynamo_shortcuts PREFIX "/shortcuts" FILES "${dynamo_shortcuts}")
    add_test(NAME editor.input COMMAND foundation_input_tests)
    set_tests_properties(editor.input PROPERTIES RUN_SERIAL TRUE)
    if(WIN32)
        # Use the pinned Qt platform plugin for the active build configuration.
        set_tests_properties(editor.input PROPERTIES TIMEOUT 60 ENVIRONMENT
            "QT_FORCE_STDERR_LOGGING=1;QT_DEBUG_PLUGINS=1;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QWindowsIntegrationPlugin>")
    endif()
endif()

# Editor tests require a native session unless explicitly verified and labeled background.
get_property(editor_tests DIRECTORY PROPERTY TESTS)
list(REMOVE_ITEM editor_tests editor.gpu-deformation editor.metal-layer ${windowless_steps})
foreach(editor_test IN LISTS editor_tests)
    set_property(TEST "${editor_test}" APPEND PROPERTY LABELS native)
endforeach()

if(FOUNDATION_TESTS)
    # No application object or window is created, so this runs without a graphical session.
    add_executable(foundation_command_catalog_tests ../tests/command_catalog_tests.cpp
        input/input.cpp input/command_catalog.cpp)
    target_link_libraries(foundation_command_catalog_tests PRIVATE Qt6::Widgets GTest::gtest GTest::gtest_main)
    foundation_target(foundation_command_catalog_tests)
    add_test(NAME editor.command-catalog COMMAND foundation_command_catalog_tests)
    set_tests_properties(editor.command-catalog PROPERTIES LABELS background)
endif()
