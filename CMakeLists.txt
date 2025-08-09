cmake_minimum_required(VERSION 3.26)
project(serial VERSION 0.1.0 LANGUAGES CXX)

option(SERIAL_BUILD_SHARED "Build shared library (.dll)" OFF)
option(SERIAL_ENABLE_ENUMERATION "Enable SetupAPI-based port listing" ON)

# Library target (compiled, not header-only)
set(SERIAL_SOURCES
  src/win32_port.cpp
  src/error.cpp
)

add_library(serial ${SERIAL_SOURCES})
add_library(serial::serial ALIAS serial)

# C++ & include dirs
target_compile_features(serial PUBLIC cxx_std_23)
target_include_directories(serial PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)

# Windows defines and warnings
if (MSVC)
  target_compile_options(serial PRIVATE /W4 /permissive- /external:W0)
endif()

target_compile_definitions(serial PRIVATE
  UNICODE
  _UNICODE
  WIN32_LEAN_AND_MEAN
  NOMINMAX
  _WIN32_WINNT=0x0601 # Windows 7
)

# Optional SetupAPI for enumeration (not implemented yet, but linked when enabled)
if (SERIAL_ENABLE_ENUMERATION)
  target_link_libraries(serial PRIVATE setupapi)
endif()

# Shared vs static
if (SERIAL_BUILD_SHARED)
  set_target_properties(serial PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

# Install rules
include(GNUInstallDirs)
install(TARGETS serial EXPORT serialTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT serialTargets NAMESPACE serial:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/serial)

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
  "${CMAKE_CURRENT_BINARY_DIR}/serialConfigVersion.cmake"
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/serialConfig.cmake"
"include(\"${CMAKE_CURRENT_LIST_DIR}/serialTargets.cmake\")")
install(FILES
  "${CMAKE_CURRENT_BINARY_DIR}/serialConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/serialConfigVersion.cmake"
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/serial)

# Examples
option(SERIAL_BUILD_EXAMPLES "Build example programs" ON)
if (SERIAL_BUILD_EXAMPLES)
  add_executable(serial_echo examples/echo.cpp)
  target_link_libraries(serial_echo PRIVATE serial::serial)
endif()

# Tests (placeholder)
option(SERIAL_BUILD_TESTS "Build unit tests" OFF)
if (SERIAL_BUILD_TESTS)
  enable_testing()
  add_executable(test_dummy tests/test_dummy.cpp)
  add_test(NAME dummy COMMAND test_dummy)
endif()