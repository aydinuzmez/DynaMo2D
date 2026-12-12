# Backport QTBUG-145239 for the pinned Qt 6.10.2 port on Apple Silicon.
# Generate the overlay from the pinned checkout so the rest of the port remains upstream.
get_filename_component(vcpkg_root "${CMAKE_TOOLCHAIN_FILE}/../../.." REALPATH BASE_DIR "${CMAKE_SOURCE_DIR}")
set(qt_port "${vcpkg_root}/ports/qtbase")
file(READ "${qt_port}/vcpkg.json" qt_manifest)
string(JSON qt_version GET "${qt_manifest}" version)
if(NOT qt_version STREQUAL "6.10.2")
    message(FATAL_ERROR "The Qt ARM64 patch requires the documented pinned vcpkg checkout.")
endif()

set(overlay "${CMAKE_BINARY_DIR}/vcpkg-overlay/qtbase")
file(COPY "${qt_port}/" DESTINATION "${overlay}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/qt-arm-yield.patch" "${overlay}/qt-arm-yield.patch" COPYONLY)
file(READ "${qt_port}/portfile.cmake" portfile)
string(REPLACE "set(\${PORT}_PATCHES\n" "set(\${PORT}_PATCHES\n        qt-arm-yield.patch\n"
    patched_portfile "${portfile}")
if(patched_portfile STREQUAL portfile)
    message(FATAL_ERROR "Could not attach the Qt ARM64 backport to the pinned port.")
endif()
file(CONFIGURE OUTPUT "${overlay}/portfile.cmake" CONTENT "${patched_portfile}" @ONLY)
list(PREPEND VCPKG_OVERLAY_PORTS "${overlay}")
