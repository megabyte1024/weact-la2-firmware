# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.30...4.4)
project(weact_la2 VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(cmake/BitoscopeBuildJobs.cmake)
include(cmake/BitoscopeOptimization.cmake)

function(bitoscope_enable_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endfunction()

add_subdirectory(tools/la2_tool)

include(cmake/BitoscopeOwnTargetWarnings.cmake)

cmake_language(DEFER CALL bitoscope_enable_warnings_on_own_targets "${CMAKE_SOURCE_DIR}")
cmake_language(DEFER CALL bitoscope_optimize_own_targets "${CMAKE_SOURCE_DIR}")

if(EXISTS "${CMAKE_SOURCE_DIR}/private/CMakeLists.txt")
  enable_testing()
  add_subdirectory(private)
endif()
