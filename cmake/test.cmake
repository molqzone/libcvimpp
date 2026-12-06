# =============================================================================
# Test configuration
# =============================================================================

option(CVIMPP_BUILD_TESTING "Build the crate tests" OFF)

if(NOT CVIMPP_BUILD_TESTING)
    return()
endif()

# googletest is vendored rather than found: the tests are cross-compiled for the
# board, and nothing on the host is a riscv64 GTest. It is a FetchContent citizen
# by design, so this costs nothing in build complexity.
include(FetchContent)

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(GTEST_HAS_ABSL OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF)

FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.17.0
    GIT_SHALLOW TRUE
    GIT_PROGRESS FALSE)
FetchContent_MakeAvailable(googletest)

# GTest's headers are third-party code: mark them SYSTEM so its warnings do not
# land on our targets.
foreach(_gtest_target gtest gtest_main)
    if(TARGET ${_gtest_target})
        get_target_property(_gtest_includes ${_gtest_target} INTERFACE_INCLUDE_DIRECTORIES)
        if(_gtest_includes)
            set_target_properties(${_gtest_target} PROPERTIES
                INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_gtest_includes}")
        endif()
        # GTest turns on its own warning set; gtest-all.cc then trips
        # -Wcharacter-conversion under Clang.
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(${_gtest_target} PRIVATE -Wno-character-conversion)
        endif()
    endif()
endforeach()
