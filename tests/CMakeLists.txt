find_package(GTest CONFIG REQUIRED)
include(GoogleTest)
add_executable(foundation_tests core_tests.cpp math_tests.cpp project_tests.cpp)
target_link_libraries(foundation_tests PRIVATE foundation_core GTest::gtest_main)
target_compile_definitions(foundation_tests PRIVATE EXPECTED_VERSION="${PROJECT_VERSION}")
foundation_target(foundation_tests)
gtest_discover_tests(foundation_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS background)

if(TARGET foundation_headless)
    foreach(mode run version invalid)
        add_test(NAME headless.${mode}
            COMMAND "${CMAKE_COMMAND}" -DPROGRAM=$<TARGET_FILE:foundation_headless>
                -DMODE=${mode} -DVERSION=${PROJECT_VERSION} -P "${CMAKE_CURRENT_SOURCE_DIR}/headless.cmake")
        set_tests_properties(headless.${mode} PROPERTIES LABELS background)
    endforeach()
endif()

if(TARGET foundation_format)
    add_executable(foundation_format_tests project_format_tests.cpp proposal_tests.cpp)
    target_link_libraries(foundation_format_tests PRIVATE foundation_format GTest::gtest_main)
    foundation_target(foundation_format_tests)
    gtest_discover_tests(foundation_format_tests DISCOVERY_MODE PRE_TEST PROPERTIES LABELS background)

    if(TARGET foundation_mcp)
        target_sources(foundation_format_tests PRIVATE agent_tests.cpp)
        target_link_libraries(foundation_format_tests PRIVATE foundation_mcp)
    endif()

    if(TARGET foundation_headless)
        add_test(NAME headless.project_workflow
            COMMAND "${CMAKE_COMMAND}" -DPROGRAM=$<TARGET_FILE:foundation_headless>
                -P "${CMAKE_CURRENT_SOURCE_DIR}/project_cli.cmake")
        set_tests_properties(headless.project_workflow PROPERTIES LABELS background)
    endif()
endif()

target_sources(foundation_tests PRIVATE render_scene_tests.cpp)
target_link_libraries(foundation_tests PRIVATE foundation_render_scene)

target_sources(foundation_tests PRIVATE rig_tests.cpp animation_tests.cpp deformation_tests.cpp)
if(TARGET foundation_format_tests)
    target_sources(foundation_format_tests PRIVATE rig_format_tests.cpp)
endif()

if(TARGET foundation_python AND TARGET foundation_headless)
    add_test(NAME headless.python_script
        COMMAND "${CMAKE_COMMAND}" -DPROGRAM=$<TARGET_FILE:foundation_headless>
            -P "${CMAKE_CURRENT_SOURCE_DIR}/python_script.cmake")
    set_tests_properties(headless.python_script PROPERTIES LABELS background)
endif()

if(FOUNDATION_MCP AND FOUNDATION_PYTHON AND TARGET foundation_headless)
    add_test(NAME headless.mcp_workflow COMMAND "${Python_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/mcp_workflow.py" $<TARGET_FILE:foundation_headless>)
    add_test(NAME headless.mcp_animation COMMAND "${Python_EXECUTABLE}"
             "${CMAKE_CURRENT_SOURCE_DIR}/mcp_animation.py" $<TARGET_FILE:foundation_headless>)
    set_tests_properties(headless.mcp_workflow headless.mcp_animation PROPERTIES LABELS background TIMEOUT 20)
endif()

# The inventory check reads the source tree only. It has not been verified on Windows.
find_program(FOUNDATION_INVENTORY_PYTHON python3)
if(APPLE AND FOUNDATION_INVENTORY_PYTHON)
    add_test(NAME tools.ui_inventory COMMAND "${FOUNDATION_INVENTORY_PYTHON}" -m unittest tests.test_ui_designer
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(tools.ui_inventory PROPERTIES LABELS background TIMEOUT 60)
endif()
