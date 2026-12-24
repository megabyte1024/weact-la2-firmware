# SPDX-License-Identifier: MIT

add_library(la2_libusb INTERFACE)
# WHY: vcpkg's libusb has no CMake config, and MSVC has no pkg-config of its own.
if(MSVC)
  find_path(LIBUSB_INCLUDE_DIR NAMES libusb.h PATH_SUFFIXES libusb-1.0)
  find_library(LIBUSB_LIBRARY NAMES libusb-1.0)
  if(NOT LIBUSB_INCLUDE_DIR OR NOT LIBUSB_LIBRARY)
    message(FATAL_ERROR
        "libusb-1.0 not found: install it with vcpkg (vcpkg install libusb:x64-windows) and configure with "
        "-DCMAKE_TOOLCHAIN_FILE=<vcpkg folder>/scripts/buildsystems/vcpkg.cmake")
  endif()
  target_include_directories(la2_libusb SYSTEM INTERFACE ${LIBUSB_INCLUDE_DIR})
  target_link_libraries(la2_libusb INTERFACE ${LIBUSB_LIBRARY})
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
  target_link_libraries(la2_libusb INTERFACE PkgConfig::LIBUSB)
endif()
if(WIN32)
  # WHY: libusb.h includes windows.h: its min and max macros break std::min, its winsock.h clashes with winsock2.h.
  target_compile_definitions(la2_libusb INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_library(la2_tool_parts STATIC device_choice.cpp firmware_link.cpp libusb_connection.cpp pulse_check.cpp
            stream_reader.cpp wch_request.cpp)
if(WIN32)
  target_sources(la2_tool_parts PRIVATE windows_connection.cpp)
  target_link_libraries(la2_tool_parts PRIVATE cfgmgr32)
endif()
target_include_directories(la2_tool_parts PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ../../protocol)
target_link_libraries(la2_tool_parts PUBLIC la2_libusb)
target_compile_features(la2_tool_parts PUBLIC cxx_std_23)

add_executable(la2_tool la2_tool.cpp)
target_link_libraries(la2_tool PRIVATE la2_tool_parts)
set_target_properties(la2_tool PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
