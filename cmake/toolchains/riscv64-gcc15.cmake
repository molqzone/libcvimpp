# =============================================================================
# Cross toolchain: riscv64-linux-gnu GCC 15, against the board rootfs
# =============================================================================
#
# The camera stack's public headers use C++23 library features that GCC only
# shipped in 15 (std::format), so the Buildroot 12.2 compiler this project used
# before cannot build them. The toolchain is Debian's riscv64 cross GCC, unpacked
# under a prefix rather than installed (see
# /home/keruth/Development/gcc15-riscv64/wrappers), so the compiler is named by
# its wrapper: the wrapper fixes LD_LIBRARY_PATH for cc1plus and PATH for the
# matching binutils.
#
# The target sysroot is the board's own Debian rootfs -- it carries the glibc and
# libstdc++ the board actually runs. This compiler has no target libc of its own,
# so the sysroot is not optional.
#
#   CVIMPP_TARGET_SYSROOT=/path/to/<board>/rootfs \
#   cmake --preset release
#
# The sysroot comes from the environment, not from -D: CMake re-reads this file in
# the nested try_compile projects it spawns for compiler detection, and those
# inherit the environment but not this project's cache.
# =============================================================================

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR riscv64)

if(DEFINED ENV{CVIMPP_TARGET_SYSROOT} AND NOT "$ENV{CVIMPP_TARGET_SYSROOT}" STREQUAL "")
    set(CVIMPP_TARGET_SYSROOT "$ENV{CVIMPP_TARGET_SYSROOT}")
endif()

if(NOT CVIMPP_TARGET_SYSROOT)
    message(FATAL_ERROR
        "CVIMPP_TARGET_SYSROOT must point at the board rootfs (the Debian one), "
        "set in the environment")
endif()

if(NOT EXISTS "${CVIMPP_TARGET_SYSROOT}/usr/include/c++")
    message(FATAL_ERROR
        "${CVIMPP_TARGET_SYSROOT} has no libstdc++ headers; it is not a board rootfs")
endif()

if(NOT DEFINED GUIDANCE_CROSS_PREFIX)
    if(DEFINED ENV{GUIDANCE_CROSS_PREFIX})
        set(GUIDANCE_CROSS_PREFIX "$ENV{GUIDANCE_CROSS_PREFIX}")
    else()
        set(GUIDANCE_CROSS_PREFIX "/home/keruth/Development/gcc15-riscv64/wrappers/riscv64-linux-gnu-")
    endif()
endif()

set(CMAKE_C_COMPILER "${GUIDANCE_CROSS_PREFIX}gcc")
set(CMAKE_CXX_COMPILER "${GUIDANCE_CROSS_PREFIX}g++")
set(CMAKE_SYSROOT "${CVIMPP_TARGET_SYSROOT}")

# The board rootfs ships runtime sonames (libatomic.so.1) but not the dev
# symlinks, so the linker needs the directory to resolve them transitively.
set(_guidance_target_libdir "${CVIMPP_TARGET_SYSROOT}/usr/lib/riscv64-linux-gnu")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,-rpath-link,${_guidance_target_libdir}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-Wl,-rpath-link,${_guidance_target_libdir}")

# pkg-config must read the target's .pc files, not the host's.
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CVIMPP_TARGET_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR}
    "${CVIMPP_TARGET_SYSROOT}/usr/lib/riscv64-linux-gnu/pkgconfig:${CVIMPP_TARGET_SYSROOT}/usr/share/pkgconfig")

set(CMAKE_FIND_ROOT_PATH "${CVIMPP_TARGET_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
