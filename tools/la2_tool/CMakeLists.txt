# SPDX-License-Identifier: MIT

find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)

add_library(la2_tool_parts STATIC firmware_link.cpp pulse_check.cpp stream_reader.cpp)
target_include_directories(la2_tool_parts PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ../../protocol)
target_link_libraries(la2_tool_parts PUBLIC PkgConfig::LIBUSB)
target_compile_features(la2_tool_parts PUBLIC cxx_std_23)

add_executable(la2_tool la2_tool.cpp)
target_link_libraries(la2_tool PRIVATE la2_tool_parts)
set_target_properties(la2_tool PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
