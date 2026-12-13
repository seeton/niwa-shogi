cmake_minimum_required(VERSION 3.14)
project(ShogiEngine CXX)
find_package(Threads REQUIRED)
include(CheckCXXCompilerFlag)
include(CTest)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (default Release for engine speed)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(SHOGIAI_MARCH_NATIVE "Enable host SIMD instructions (-march=native) for NNUE speed" OFF)
set(SHOGIAI_EVAL_DIR "" CACHE PATH
    "Optional directory containing 11mini nn.bin and progress.bin for the Niwa tests")

# Warnings & optimization defaults
if(MSVC)
    add_compile_options(/W3)
    if(SHOGIAI_MARCH_NATIVE)
        check_cxx_compiler_flag("/arch:AVX2" COMPILER_SUPPORTS_ARCH_AVX2)
        if(COMPILER_SUPPORTS_ARCH_AVX2)
            add_compile_options(/arch:AVX2)
        endif()
    endif()
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(SHOGIAI_MARCH_NATIVE)
        check_cxx_compiler_flag("-march=native" COMPILER_SUPPORTS_MARCH_NATIVE)
        if(COMPILER_SUPPORTS_MARCH_NATIVE)
            add_compile_options(-march=native)
        endif()
        if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            # Avoid MinGW-w64 GCC PR65782 / PR54412 (.seh_savexmm %xmm16+ & ZMM SEH spills)
            add_compile_options(-mno-avx512f)
        endif()
    endif()
endif()

# ---- Engine library (shared between the USI engine, C API, benchmark, and tests) ----
add_library(shogi_core STATIC
    src/board.cpp
    src/movegen.cpp
    src/eval.cpp
    src/search.cpp
    src/NiwaCandidate.cpp
)
target_include_directories(shogi_core PUBLIC src)
target_link_libraries(shogi_core PUBLIC Threads::Threads)

# ---- 1. Main USI engine executable ----
add_executable(shogi_engine src/main.cpp)
target_link_libraries(shogi_engine PRIVATE shogi_core)

add_executable(horizon bench/horizon.cpp)
target_link_libraries(horizon PRIVATE shogi_core)

add_executable(niwa_timed bench/timed.cpp)
target_link_libraries(niwa_timed PRIVATE shogi_core)

if(BUILD_TESTING)
    # Feed the actual binary a USI handshake without a shell or a GUI.
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/usi-input.txt" CONTENT "usi\nquit\n")
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/check-usi.cmake" CONTENT [=[
        execute_process(COMMAND "${ENGINE}"
            INPUT_FILE "${CMAKE_CURRENT_LIST_DIR}/usi-input.txt"
            OUTPUT_VARIABLE response OUTPUT_STRIP_TRAILING_WHITESPACE
            RESULT_VARIABLE result TIMEOUT 10)
        if(NOT result STREQUAL "0" OR NOT response MATCHES "(^|\n)usiok$")
            message(FATAL_ERROR "USI handshake failed (${result}): ${response}")
        endif()
    ]=])
    add_test(NAME usi_handshake COMMAND "${CMAKE_COMMAND}"
        "-DENGINE=$<TARGET_FILE:shogi_engine>" -P "${CMAKE_CURRENT_BINARY_DIR}/check-usi.cmake")
    set_tests_properties(usi_handshake PROPERTIES LABELS usi)

    add_executable(niwa_board tests/niwa_board.cpp)
    target_link_libraries(niwa_board PRIVATE shogi_core)
    add_test(NAME niwa_board COMMAND niwa_board)
    set_tests_properties(niwa_board PROPERTIES LABELS niwa)

    add_executable(replay tests/replay.cpp)
    target_link_libraries(replay PRIVATE shogi_core)
    add_test(NAME replay COMMAND replay "${CMAKE_CURRENT_SOURCE_DIR}/bench")
    set_tests_properties(replay PROPERTIES LABELS niwa)

    # Never copy or embed the weights. USI uses EvalDir at runtime; the
    # optional CMake path is passed only to tests requiring this network.
    if(SHOGIAI_EVAL_DIR)
        get_filename_component(eval_dir "${SHOGIAI_EVAL_DIR}" ABSOLUTE)
        add_test(NAME horizon COMMAND horizon "${eval_dir}"
            "${CMAKE_CURRENT_SOURCE_DIR}/bench/results/games-100.usi")
        set_tests_properties(horizon PROPERTIES LABELS "niwa;nnue" RESOURCE_LOCK niwa_weights)
        add_test(NAME horizon_trial COMMAND horizon "${eval_dir}"
            "${CMAKE_CURRENT_SOURCE_DIR}/research/king-safety/games-100.usi")
        set_tests_properties(horizon_trial PROPERTIES LABELS "niwa;nnue" RESOURCE_LOCK niwa_weights)
        foreach(weight IN ITEMS nn.bin progress.bin)
            if(NOT EXISTS "${eval_dir}/${weight}" OR IS_DIRECTORY "${eval_dir}/${weight}")
                message(FATAL_ERROR "SHOGIAI_EVAL_DIR must contain ${weight}: ${eval_dir}")
            endif()
        endforeach()
    else()
        message(STATUS "Set SHOGIAI_EVAL_DIR to enable the 11mini evaluation and search tests")
    endif()

    foreach(check IN ITEMS niwa_eval niwa_search bridge)
        add_executable(${check} tests/${check}.cpp)
        target_link_libraries(${check} PRIVATE shogi_core)
        add_test(NAME ${check} COMMAND ${check} "${eval_dir}")
        set_tests_properties(${check} PROPERTIES LABELS "niwa;nnue" RESOURCE_LOCK niwa_weights)
        if(NOT SHOGIAI_EVAL_DIR)
            set_tests_properties(${check} PROPERTIES DISABLED TRUE)
        endif()
    endforeach()
    # GCC 8 shipped std::filesystem in a separate standard library archive.
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9)
        target_link_libraries(niwa_eval PRIVATE stdc++fs)
    endif()
endif()
