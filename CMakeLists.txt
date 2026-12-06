cmake_minimum_required(VERSION 3.20)

project(cvimpp VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(cvi)
include(crate-utils)
include(test)

if(NOT CVIMPP_HEADERS_ONLY)
    # Crates that reach the sensor path record DT_NEEDED on the vendor sensor
    # libraries; their sonames have to resolve when an example is linked.
    add_link_options("-Wl,-rpath-link,${CVIMPP_MIDDLEWARE_DIR}/lib")
endif()

option(CVIMPP_BUILD_EXAMPLES "Build each crate's examples" ON)
option(CVIMPP_HEADERS_ONLY "Use the vendor headers without the target libraries (host compile check)" OFF)

add_subdirectory(crates)

# Diagnostics live outside the crate model: they link the vendor headers
# directly, which no crate is allowed to expose. They are executables, so they
# need the real libraries and do not exist in the headers-only check.
if(NOT CVIMPP_HEADERS_ONLY)
add_executable(cvi_probe tools/probe.cpp)
target_link_libraries(cvi_probe PRIVATE cvi_sys cvi_frame cvi_vpss cvi_venc cvi::mpi)
target_compile_options(cvi_probe PRIVATE -Wall -Wextra -Wpedantic)

add_executable(cvi_venc_try tools/venc_try.cpp)
target_link_libraries(cvi_venc_try PRIVATE cvi_sys cvi_venc cvi::mpi)
target_compile_options(cvi_venc_try PRIVATE -Wall -Wextra -Wpedantic)
endif()
