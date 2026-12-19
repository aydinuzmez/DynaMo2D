string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef run_id)
set(dir "${CMAKE_CURRENT_BINARY_DIR}/python-script-${run_id}")
file(MAKE_DIRECTORY "${dir}")
set(project "${dir}/example.dynamo")
set(script "${dir}/trusted.py")

function(invoke expected action)
    execute_process(COMMAND "${PROGRAM}" "${action}" "${project}" ${ARGN}
        RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE diagnostic TIMEOUT 15)
    if(NOT status STREQUAL expected)
        message(FATAL_ERROR "${action}: exit ${status}, expected ${expected}. ${output} ${diagnostic}")
    endif()
    set(result "${output}" PARENT_SCOPE)
endfunction()

invoke(0 new "Python fixture")
file(READ "${project}" original)
string(JSON original_revision GET "${original}" revision)
math(EXPR expected_revision "${original_revision} + 1")
file(WRITE "${script}" [=[
import sys
assert sys.flags.isolated and sys.flags.no_site and sys.flags.safe_path
assert "" not in sys.path
assert snapshot["metadata"]["name"] == "Python fixture"
print("trusted preview")
commands = [{"type": "create", "name": "Prepared bone"}]
submit(commands)
commands[0]["name"] = "Later mutation"
]=])
invoke(0 script "${script}" --dry-run)
string(JSON name GET "${result}" commands 0 name)
string(JSON stdout GET "${result}" output)
if(NOT name STREQUAL "Prepared bone" OR NOT stdout STREQUAL "trusted preview\n")
    message(FATAL_ERROR "Dry run did not capture a stable plan and its output")
endif()
file(READ "${project}" unchanged)
if(NOT original STREQUAL unchanged)
    message(FATAL_ERROR "Dry run changed project bytes")
endif()

invoke(0 script "${script}" --apply)
file(READ "${project}" applied)
string(JSON revision GET "${applied}" revision)
string(JSON name GET "${applied}" objects 0 name)
if(NOT revision EQUAL expected_revision OR NOT name STREQUAL "Prepared bone")
    message(FATAL_ERROR "Apply did not commit the staged command")
endif()

file(WRITE "${script}" [=[
submit([{"type": "create", "name": "Never committed"}])
raise RuntimeError("intentional script failure")
]=])
invoke(1 script "${script}" --apply)
if(NOT result MATCHES "intentional script failure")
    message(FATAL_ERROR "Missing Python exception diagnostic")
endif()
file(READ "${project}" unchanged)
if(NOT applied STREQUAL unchanged)
    message(FATAL_ERROR "Script exception changed project bytes")
endif()

file(WRITE "${script}" [=[
submit([{"type": "create", "name": "Never committed"}, {"type": "unsupported"}])
]=])
invoke(1 script "${script}" --apply)
file(READ "${project}" unchanged)
if(NOT applied STREQUAL unchanged)
    message(FATAL_ERROR "Rejected command batch changed project bytes")
endif()
file(REMOVE_RECURSE "${dir}")
