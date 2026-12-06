# =============================================================================
# Cross toolchain: clang targeting riscv64-linux-gnu, against the board rootfs
# =============================================================================
#
# Why not GCC: a GCC binary's target is fixed when it is configured
# (`gcc -v` -> "Target: x86_64-redhat-linux"), and there is no --target switch.
# The host's GCC 16 therefore cannot emit riscv64 code, while clang can: it is a
# native cross compiler, so `--target=riscv64-linux-gnu` is a driver flag.
#
# The sysroot is the board's own Debian rootfs, which carries the libstdc++
# headers and linker scripts the board actually runs. That is what makes
# `std::format` available here: Buildroot's 12.2 staging sysroot has libstdc++
# 12, which ships <expected> but no <format>.
#
# usage:
#   CVIMPP_TARGET_SYSROOT=/path/to/<board>/rootfs \
#   cmake -B build/clang -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/riscv64-clang.cmake \
#     -DCVIMPP_MIDDLEWARE_DIR=/path/to/<board>/middleware
#
# The sysroot comes from the environment, not from -D: CMake re-reads this file
# in the nested try_compile projects it spawns for compiler detection, and those
# inherit the environment but not this project's cache.
# =============================================================================

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR riscv64)

if(DEFINED ENV{CVIMPP_TARGET_SYSROOT} AND NOT "$ENV{CVIMPP_TARGET_SYSROOT}" STREQUAL "")
    set(CVIMPP_TARGET_SYSROOT "$ENV{CVIMPP_TARGET_SYSROOT}")
endif()

if(NOT CVIMPP_TARGET_SYSROOT)
    message(FATAL_ERROR
        "CVIMPP_TARGET_SYSROOT must point at the board rootfs (the Debian one, "
        "not the Buildroot staging directory), set in the environment")
endif()

if(NOT EXISTS "${CVIMPP_TARGET_SYSROOT}/usr/include/c++")
    message(FATAL_ERROR
        "${CVIMPP_TARGET_SYSROOT} has no libstdc++ headers; it is not a board rootfs")
endif()

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET riscv64-linux-gnu)
set(CMAKE_CXX_COMPILER_TARGET riscv64-linux-gnu)
set(CMAKE_SYSROOT "${CVIMPP_TARGET_SYSROOT}")

# The Debian rootfs ships runtime sonames (libatomic.so.1) but not the dev
# symlinks, so the linker needs the directory to resolve them transitively.
set(_cvimpp_target_libdir "${CVIMPP_TARGET_SYSROOT}/usr/lib/riscv64-linux-gnu")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-Wl,-rpath-link,${_cvimpp_target_libdir}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-Wl,-rpath-link,${_cvimpp_target_libdir}")

# pkg-config would otherwise read the host's .pc files and hand the target build
# host paths and host architectures. Point it inside the sysroot.
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CVIMPP_TARGET_SYSROOT}")
set(ENV{PKG_CONFIG_LIBDIR}
    "${CVIMPP_TARGET_SYSROOT}/usr/lib/riscv64-linux-gnu/pkgconfig:${CVIMPP_TARGET_SYSROOT}/usr/share/pkgconfig")

set(CMAKE_FIND_ROOT_PATH "${CVIMPP_TARGET_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
