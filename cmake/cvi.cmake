# =============================================================================
# The CVI MPI as one imported target
# =============================================================================
#
# The middleware is prebuilt per board and lives under
#
#   <board>-sd/middleware/include          cvi_*.h
#   <board>-sd/middleware/lib/lib*.a       the MPI archives
#   <board>-sd/kernel/riscv/usr/include    linux/cvi_*.h (the uapi headers)
#
# Headers and archives must come from the same board build: the archives talk to
# the kernel drivers through the uapi structs. `cvi::mpi` carries both, plus the
# sensor macros described below.
# =============================================================================

include_guard(GLOBAL)

# A consuming project should not have to know this flag exists: the presets pass
# it as a cache entry, but `add_subdirectory` users only have the environment the
# board build already exports.
# The public headers use C++23 library features that GCC only shipped in 15
# (std::format). Fail at configure time with the version, instead of two hundred
# lines into a compile with "format: No such file or directory".
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15)
    message(FATAL_ERROR
        "cvimpp needs GCC 15 or newer (found ${CMAKE_CXX_COMPILER_VERSION}): the "
        "public headers use <format>")
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 17)
    message(FATAL_ERROR
        "cvimpp needs Clang 17 or newer (found ${CMAKE_CXX_COMPILER_VERSION}): the "
        "public headers use <format>")
endif()

if(NOT CVIMPP_MIDDLEWARE_DIR AND DEFINED ENV{CVIMPP_MIDDLEWARE_DIR})
    set(CVIMPP_MIDDLEWARE_DIR "$ENV{CVIMPP_MIDDLEWARE_DIR}")
endif()

if(NOT CVIMPP_MIDDLEWARE_DIR)
    message(FATAL_ERROR
        "CVIMPP_MIDDLEWARE_DIR must point at boards/<board>-sd/middleware")
endif()

get_filename_component(_cvi_board "${CVIMPP_MIDDLEWARE_DIR}/.." ABSOLUTE)

set(_cvi_includes
    ${CVIMPP_MIDDLEWARE_DIR}/include
    ${CVIMPP_MIDDLEWARE_DIR}/include/isp/cv181x
    ${CVIMPP_MIDDLEWARE_DIR}/modules/isp/include/cv181x
    ${CVIMPP_MIDDLEWARE_DIR}/sample/common
    ${CVIMPP_MIDDLEWARE_DIR}/component/isp/common
    ${_cvi_board}/kernel/riscv/usr/include)

foreach(_dir IN LISTS _cvi_includes)
    if(NOT IS_DIRECTORY "${_dir}")
        message(FATAL_ERROR "CVI include directory not found: ${_dir}")
    endif()
endforeach()

add_library(cvi_mpi INTERFACE)
add_library(cvi::mpi ALIAS cvi_mpi)

# Vendor headers are SYSTEM: their warnings are not ours to fix.
target_include_directories(cvi_mpi SYSTEM INTERFACE ${_cvi_includes})

# `SAMPLE_SNS_TYPE_E`'s numbering is itself guarded by these macros, so every
# translation unit must define exactly the same set: one fewer and the enum this
# code sees is shifted by one against the enum the archive resolved the ini
# against, and the sensor lookup returns NULL ("fail to find pstSnsObj").
target_compile_definitions(cvi_mpi INTERFACE
    __CV181X__
    ARCH_CV181X
    SENSOR_SMS_SC035HGS)

if(CVIMPP_HEADERS_ONLY)
    # Host compile check: the vendor headers are architecture-neutral C, but the
    # archives are target code, so nothing may be linked against them.
    message(STATUS "cvi::mpi: headers only, no vendor libraries are linked")
    return()
endif()

# Names without a slash become `lib<name>.a`; a relative path is used as is. The
# three 3rd-party archives are pulled in by `libsample.a`'s ini/cli parsing, which
# is why they appear only once `camera` starts using the vendor bring-up.
set(_cvi_names
    sample isp isp_algo ae awb af cvi_bin cvi_bin_isp
    vi vpss venc vdec vo rgn sys cvi_ive misc gdc raw_dump json-c
    3rd/libini.a 3rd/libcli.a)

set(_cvi_archives)
foreach(_name IN LISTS _cvi_names)
    if(_name MATCHES "/")
        set(_path "${CVIMPP_MIDDLEWARE_DIR}/lib/${_name}")
    else()
        set(_path "${CVIMPP_MIDDLEWARE_DIR}/lib/lib${_name}.a")
    endif()
    if(NOT EXISTS "${_path}")
        message(FATAL_ERROR "CVI archive not found: ${_path}")
    endif()
    list(APPEND _cvi_archives "${_path}")
endforeach()

# The CVI archives are mutually recursive, so the whole vendor closure is kept
# in one --start-group and handed to every consumer as a single item.
target_link_directories(cvi_mpi INTERFACE
    ${CVIMPP_MIDDLEWARE_DIR}/lib
    ${CVIMPP_MIDDLEWARE_DIR}/lib/3rd)

# The sensor libraries are DT_NEEDED of the archives that use them, not of this
# library: `--as-needed` keeps them out of a crate that has no VI code while
# `-rpath-link` lets the linker resolve them for the ones that do. They are named
# by absolute path because `-l:name` needs a `-L` that reaches every consumer, and
# a consumer linking a crate does not inherit this target's link directories.
target_link_options(cvi_mpi INTERFACE "-Wl,-rpath-link,${CVIMPP_MIDDLEWARE_DIR}/lib")

target_link_libraries(cvi_mpi INTERFACE
    "-Wl,--start-group"
    ${_cvi_archives}
    "-Wl,--end-group"
    "-Wl,--push-state,--as-needed"
    "${CVIMPP_MIDDLEWARE_DIR}/lib/libsns_full.so"
    "${CVIMPP_MIDDLEWARE_DIR}/lib/libsns_sc035hgs.so"
    "-Wl,--pop-state"
    atomic
    pthread
    dl
    m)
