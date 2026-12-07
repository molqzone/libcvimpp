# =============================================================================
# Crate utilities: Rust-style C++ project organization
# =============================================================================
#
#   crates/<name>/
#     CMakeLists.txt
#     src/        *.hpp non-private by convention, *.cpp sources
#     tests/      *_test.cpp, built when GTest is available
#     examples/   *.cpp, always built so examples cannot rot
#
#   crate(NAME <target> TYPE <SHARED|STATIC|INTERFACE> [DEPS ..] [PRIVATE_DEPS ..])
#
# Every src/ header is public by convention, so private implementation belongs
# in translation units or in a sibling `*.cpp`. Dependency visibility is the
# only visibility this API exposes; compiler and linker options are local
# escape hatches, not part of the crate contract.
# =============================================================================

include_guard(GLOBAL)

function(crate)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "NAME;TYPE" "DEPS;PRIVATE_DEPS;SOURCES")

    if(NOT ARG_NAME)
        message(FATAL_ERROR "crate(): NAME is required")
    endif()
    if(NOT ARG_TYPE)
        message(FATAL_ERROR "crate(${ARG_NAME}): TYPE is required")
    endif()

    set(_src_dir "${CMAKE_CURRENT_SOURCE_DIR}/src")

    if(ARG_SOURCES)
        set(_sources ${ARG_SOURCES})
    else()
        file(GLOB_RECURSE _sources CONFIGURE_DEPENDS "${_src_dir}/*.cpp" "${_src_dir}/*.c")
    endif()

    if(NOT _sources)
        message(FATAL_ERROR "crate(${ARG_NAME}): no sources under ${_src_dir}")
    endif()

    add_library("${ARG_NAME}" "${ARG_TYPE}" ${_sources})
    # Public headers use C++23 (std::expected, std::format, std::to_underlying),
    # so the requirement travels with the target instead of relying on the
    # consuming project's CMAKE_CXX_STANDARD.
    target_compile_features("${ARG_NAME}" PUBLIC cxx_std_23)
    target_include_directories("${ARG_NAME}" PUBLIC "${_src_dir}")
    target_compile_options("${ARG_NAME}" PRIVATE -Wall -Wextra -Wpedantic)

    if(ARG_DEPS)
        target_link_libraries("${ARG_NAME}" PUBLIC ${ARG_DEPS})
    endif()
    if(ARG_PRIVATE_DEPS)
        target_link_libraries("${ARG_NAME}" PRIVATE ${ARG_PRIVATE_DEPS})
    endif()

    # Examples are compiled and linked, never registered as tests: the build
    # proves they still work against the current API.
    file(GLOB _examples CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp")
    if(NOT CVIMPP_BUILD_EXAMPLES)
        set(_examples)
    endif()
    foreach(_file IN LISTS _examples)
        get_filename_component(_stem "${_file}" NAME_WE)
        set(_target "${ARG_NAME}_${_stem}")
        add_executable("${_target}" "${_file}")
        target_link_libraries("${_target}" PRIVATE "${ARG_NAME}")
        target_compile_options("${_target}" PRIVATE -Wall -Wextra -Wpedantic)
    endforeach()

    # Tests need a cross-built GTest, which this tree does not fetch yet; the
    # hook stays so `tests/*_test.cpp` is discovered the day it is added.
    file(GLOB _tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*_test.cpp")
    if(_tests AND TARGET GTest::gtest_main)
        foreach(_file IN LISTS _tests)
            get_filename_component(_stem "${_file}" NAME_WE)
            set(_target "${ARG_NAME}_${_stem}")
            add_executable("${_target}" "${_file}")
            target_link_libraries("${_target}" PRIVATE GTest::gtest_main "${ARG_NAME}")
            # gtest-printers.h trips -Wcharacter-conversion. The directory arrives
            # through the link interface as a plain -I, so marking it SYSTEM does
            # not reach it; suppressing the one warning is the narrow fix.
            if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
                target_compile_options("${_target}" PRIVATE -Wno-character-conversion)
            endif()
            add_test(NAME "${_target}" COMMAND "${_target}")
        endforeach()
    elseif(_tests)
        message(STATUS "crate(${ARG_NAME}): tests found but GTest::gtest_main is unavailable, not built")
    endif()
endfunction()
