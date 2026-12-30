###############################################################################
#  Copyright (c) 2016-2023 Joel de Guzman
#
#  Distributed under the MIT License (https://opensource.org/licenses/MIT)
###############################################################################
cmake_minimum_required(VERSION 3.15.0)
include(${CMAKE_ROOT}/Modules/ExternalProject.cmake)

# When using vcpkg as a submodule, add installed packages to the prefix path
# so find_package works regardless of whether manifest-mode auto-install ran.
if (DEFINED CMAKE_TOOLCHAIN_FILE AND CMAKE_TOOLCHAIN_FILE MATCHES "lib/external/vcpkg")
   if (NOT DEFINED VCPKG_TARGET_TRIPLET)
      if (APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64")
         set(VCPKG_TARGET_TRIPLET "arm64-osx")
      elseif (APPLE)
         set(VCPKG_TARGET_TRIPLET "x64-osx")
      elseif (WIN32)
         set(VCPKG_TARGET_TRIPLET "x64-windows")
      else()
         set(VCPKG_TARGET_TRIPLET "x64-linux")
      endif()
   endif()
   list(APPEND CMAKE_PREFIX_PATH
      "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg_installed/${VCPKG_TARGET_TRIPLET}"
   )
endif()

project(artist LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)

if (POLICY CMP0135)
   cmake_policy(SET CMP0135 NEW)
endif()

# Ensure presence of Git submodules (when not using a source tarball)
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
   find_package(Git REQUIRED)
   # A submodule is fetched only if it is not checked out yet (it has no
   # .git). libunibreak has no CMakeLists.txt to look for, and updating a
   # submodule that is there would undo a move of it not yet committed.
   function(git_submodule_check dir)
      if (NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/.git")
         execute_process(COMMAND ${GIT_EXECUTABLE} submodule update --init --recursive -- ${dir}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMAND_ERROR_IS_FATAL ANY)
      endif()
   endfunction()
   git_submodule_check(lib/external/libunibreak)
   git_submodule_check(lib/infra)
endif()

set(DEFAULT_BUILD_TYPE "Release")
if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
   message(STATUS "Setting build type to '${DEFAULT_BUILD_TYPE}' as none was specified.")
   set(CMAKE_BUILD_TYPE "${DEFAULT_BUILD_TYPE}" CACHE
      STRING "Choose the type of build." FORCE)
   # Set the possible values of build type for cmake-gui
   set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
     "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()

include(CheckIPOSupported)
check_ipo_supported(RESULT IPO_SUPPORTED)
if (IPO_SUPPORTED)
   message(STATUS "Link-time optimization supported. Will be enabled in Release build type")
endif()

option(ARTIST_QUARTZ_2D "build Artist using quartz 2d on MacOS" OFF)
option(ARTIST_SKIA "build Artist using skia" OFF)
option(ARTIST_CAIRO "build Artist using cairo" OFF)
option(ARTIST_DIRECT2D "build Artist using Direct2D on Windows" OFF)
option(ARTIST_RECORDING "build Artist with the headless recording backend" OFF)

# With no backend chosen, use the platform's native one: Direct2D on
# Windows, Quartz 2D on macOS, Cairo elsewhere.
if (NOT (ARTIST_QUARTZ_2D OR ARTIST_SKIA OR ARTIST_CAIRO OR ARTIST_DIRECT2D
      OR ARTIST_RECORDING))
  if (WIN32)
    set(ARTIST_DIRECT2D ON)
  elseif (APPLE)
    set(ARTIST_QUARTZ_2D ON)
  else()
    set(ARTIST_CAIRO ON)
  endif()
endif()

if (ARTIST_RECORDING)
  set(ARTIST_DIRECT2D OFF)
  set(ARTIST_SKIA OFF)
  set(ARTIST_QUARTZ_2D OFF)
  set(ARTIST_CAIRO OFF)
elseif (ARTIST_DIRECT2D)
  set(ARTIST_SKIA OFF)
  set(ARTIST_QUARTZ_2D OFF)
  set(ARTIST_CAIRO OFF)
elseif (ARTIST_CAIRO)
  set(ARTIST_SKIA OFF)
  set(ARTIST_QUARTZ_2D OFF)
elseif (ARTIST_SKIA)
  set(ARTIST_QUARTZ_2D OFF)
endif()

if (ARTIST_RECORDING)
   message(STATUS "Building Artist lib with the recording backend.")
elseif (ARTIST_DIRECT2D AND WIN32)
   message(STATUS "Building Artist lib for Win32 with Direct2D.")
elseif (ARTIST_SKIA AND WIN32)
   message(STATUS "Building Artist lib for Win32 with Skia.")
elseif (ARTIST_SKIA AND APPLE)
   message(STATUS "Building Artist lib for MacOS with Skia.")
elseif (ARTIST_QUARTZ_2D AND APPLE)
   message(STATUS "Building Artist lib for MacOS with Quartz2D.")
elseif (ARTIST_CAIRO)
   message(STATUS "Building Artist lib with Cairo.")
endif()

# The Direct2D backend (and Catch2, used by the tests) rely on C++ exceptions.
# The base MSVC flags don't enable unwind semantics (C4530), so a throw would
# fail-fast (0xC0000409) instead of unwinding. Enable /EHsc for all targets.
if (MSVC AND ARTIST_DIRECT2D)
   add_compile_options(/EHsc)
endif()

# The MSVC v14.39 (VS 17.9) optimizer miscompiles the Direct2D backend: a plain
# /O2 build emitted spurious geometry on the per-corner round-rect path (the
# "shapes2 / Drawing2" artifact). This is a compiler codegen bug, not Artist —
# clang-cl and MSVC v14.44 (VS 17.14) both render correctly, Debug and ASan are
# clean, and the implicated locals are properly initialized. Require a known-good
# toolset (MSVC_VERSION 1944 == v14.44) rather than ship a silently wrong build.
if (MSVC AND ARTIST_DIRECT2D AND MSVC_VERSION LESS 1944)
   message(FATAL_ERROR
      "The Direct2D backend requires the MSVC v14.44 toolset (Visual Studio "
      "17.14) or newer. Toolsets up to v14.39 miscompile it under /O2 (the "
      "Drawing2 codegen bug). Detected MSVC_VERSION=${MSVC_VERSION}. Update the "
      "\"MSVC v143\" C++ build tools, or build with clang-cl.")
endif()

if (APPLE)
   if (NOT CMAKE_OSX_ARCHITECTURES)
      set(CMAKE_OSX_ARCHITECTURES ${CMAKE_SYSTEM_PROCESSOR})
   endif()
   if (${CMAKE_OSX_ARCHITECTURES} STREQUAL "arm64")
      message(STATUS "Artist lib MacOS target processor: arm64.")
   elseif (${CMAKE_OSX_ARCHITECTURES} STREQUAL "x86_64")
      message(STATUS "Artist lib MacOS target processor: x86_64.")
   else()
      message(FATAL_ERROR "Unsupported MacOS compiler")
   endif()
endif()

message(STATUS "Compiler: ${CMAKE_C_COMPILER_ID}")

add_subdirectory(lib)

option(ARTIST_BUILD_EXAMPLES "build Artist library examples" ON)
option(ARTIST_BUILD_TESTS "build Artist library tests" ON)

# The examples open windows and draw; the recording backend draws nothing.
if (ARTIST_BUILD_EXAMPLES AND NOT ARTIST_RECORDING)
   add_subdirectory(examples)
endif()

if (ARTIST_BUILD_TESTS)
   enable_testing()
   add_subdirectory(test)
endif()
