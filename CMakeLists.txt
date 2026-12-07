cmake_minimum_required(VERSION 3.20)

# Standalone, this is the whole project: it owns the standard, the output
# directories, its presets and its tests. As a subproject (add_subdirectory from
# the board application) it must not touch any of that -- the application owns
# them, and pulling GTest in for a firmware build would be absurd.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(cvimpp VERSION 0.2.0 LANGUAGES C CXX)
    set(CVIMPP_STANDALONE ON)

    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)

    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
else()
    set(CVIMPP_STANDALONE OFF)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(cvi)
include(crate-utils)
if(CVIMPP_STANDALONE)
    include(test)
endif()

# Static when consumed by the firmware: the board deploys one binary, and six
# shared objects would mean six files to keep in step with it.
# The consumer decides: a firmware that ships one binary wants STATIC, anything
# else wants SHARED. A library that picks one of those by default makes the other
# case look like a build bug.
if(NOT DEFINED CVIMPP_CRATE_TYPE OR CVIMPP_CRATE_TYPE STREQUAL "")
    message(FATAL_ERROR "CVIMPP_CRATE_TYPE must be SHARED or STATIC")
endif()

if(NOT CVIMPP_HEADERS_ONLY)
    # Crates that reach the sensor path record DT_NEEDED on the vendor sensor
    # libraries; their sonames have to resolve when an example is linked.
    add_link_options("-Wl,-rpath-link,${CVIMPP_MIDDLEWARE_DIR}/lib")
endif()

option(CVIMPP_BUILD_EXAMPLES "Build each crate's examples" ON)
option(CVIMPP_HEADERS_ONLY "Use the vendor headers without the target libraries (host compile check)" OFF)

add_subdirectory(crates)

# One name to link. The application says `target_link_libraries(xr PUBLIC
# cvimpp)` and gets the whole stack, the same way it did with the monolith.
add_library(cvimpp INTERFACE)
target_link_libraries(cvimpp INTERFACE cvi_sys cvi_frame cvi_vi cvi_vpss cvi_venc cvi_camera)

# Diagnostics live outside the crate model: they link the vendor headers
# directly, which no crate is allowed to expose. They are executables, so they
# need the real libraries and do not exist in the headers-only check.
if(CVIMPP_STANDALONE AND NOT CVIMPP_HEADERS_ONLY)
add_executable(cvi_probe tools/probe.cpp)
target_link_libraries(cvi_probe PRIVATE cvi_sys cvi_frame cvi_vpss cvi_venc cvi::mpi)
target_compile_options(cvi_probe PRIVATE -Wall -Wextra -Wpedantic)

add_executable(cvi_venc_try tools/venc_try.cpp)
target_link_libraries(cvi_venc_try PRIVATE cvi_sys cvi_venc cvi::mpi)
target_compile_options(cvi_venc_try PRIVATE -Wall -Wextra -Wpedantic)
endif()
