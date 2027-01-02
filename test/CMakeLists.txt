###############################################################################
#  Copyright (c) 2016-2023 Joel de Guzman
#
#  Distributed under the MIT License (https://opensource.org/licenses/MIT)
###############################################################################
project(artist_test)

# Themed test translation units (split from the former single main.cpp).
# test_main.cpp provides the Catch main; the rest add TEST_CASEs.
set(artist_test_sources
   test_main.cpp
   golden.cpp
   golden_test.cpp
   shapes_test.cpp
   composite_test.cpp
   typography_test.cpp
   geometry_test.cpp
   image_test.cpp
   canvas_layer_test.cpp
   text_run_test.cpp
   text_layout_page_test.cpp
   canvas_transforms_page_test.cpp
   canvas_current_path_page_test.cpp
   canvas_styles_page_test.cpp
   canvas_text_page_test.cpp
   canvas_gradients_page_test.cpp
   canvas_rectangles_page_test.cpp
   canvas_images_page_test.cpp
   canvas_states_page_test.cpp
   canvas_group_test.cpp
   shadow_test.cpp
   skia_shadow_mask_test.cpp
   canvas_page_test.cpp
   canvas_context_page_test.cpp
   page_examples_test.cpp
   text_layout_render_test.cpp
   text_edit_sim_test.cpp
   text_edit_code_test.cpp
   text_layout_fuzz_test.cpp
   text_layout_bench_test.cpp
)

file(
   GLOB artist_fonts ${CMAKE_CURRENT_LIST_DIR}/../resources/fonts/*.*
)

if (APPLE)

   if (ARTIST_QUARTZ_2D)
      add_executable(
         artist_test MACOSX_BUNDLE
         ${artist_test_sources}
         detail/osx_init.mm
         ${artist_fonts}
      )
   else()
      add_executable(
         artist_test MACOSX_BUNDLE
         ${artist_test_sources}
         ${artist_fonts}
      )
   endif()

   if (ARTIST_QUARTZ_2D)
      file(
         GLOB ARTIST_FONTS ${CMAKE_CURRENT_LIST_DIR}/../resources/fonts/*.*
      )
      set_source_files_properties(
         ${ARTIST_FONTS}
         PROPERTIES
         MACOSX_PACKAGE_LOCATION Resources
      )
   endif()

   target_link_options(artist_test PRIVATE -framework AppKit)

   # A GPU surface, as a view's, for what Skia does only on the GPU.
   if (ARTIST_SKIA)
      target_sources(artist_test PRIVATE detail/skia_gpu.mm)
      set_source_files_properties(detail/skia_gpu.mm PROPERTIES
         COMPILE_FLAGS "-fobjc-arc")
      target_link_options(artist_test PRIVATE "SHELL:-framework Metal")
   endif()

elseif (MSVC)

   add_executable(
      artist_test
      ${artist_test_sources}
   )
   # Follow the configuration being built, as the library does: keyed off
   # CMAKE_BUILD_TYPE, RelWithDebInfo got the debug runtime and the link
   # failed against the library's release one.
   set_property(TARGET artist_test PROPERTY
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
   )

elseif (UNIX)

   add_executable(
      artist_test
      ${artist_test_sources}
   )

endif()

file(
   COPY ../resources/fonts
   DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/resources
)

target_link_libraries(artist_test artist)

# `canvas::left | canvas::middle` must not warn about arithmetic between two
# enums: canvas.hpp provides the operator. Make the warning an error in the
# file that uses the idiom most, where the compiler knows the warning.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-Werror=deprecated-enum-enum-conversion
   ARTIST_HAS_ENUM_ENUM_WARNING)
if (ARTIST_HAS_ENUM_ENUM_WARNING)
   set_source_files_properties(canvas_text_page_test.cpp PROPERTIES
      COMPILE_OPTIONS -Werror=deprecated-enum-enum-conversion
   )
endif()

# Windows has no rpath: a DLL is found next to the executable or on PATH, so a
# test linked against a shared dependency (libwebp, Skia) dies at startup with
# 0xC0000135 unless its DLLs are beside it. Copy whatever the linker actually
# pulled in, rather than naming libraries here and going stale.
# The target may have no DLLs to copy (vcpkg's Cairo arrives as plain .lib
# paths, not imported SHARED targets, and deploys via applocal.ps1). An empty
# list would leave `cmake -E copy_if_different <dir>` with no files and fail
# the build, so switch the command to a no-op in that case.
if (WIN32 AND NOT CMAKE_VERSION VERSION_LESS 3.21)
   add_custom_command(
      TARGET artist_test POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E
         $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:artist_test>>,copy_if_different,true>
         $<TARGET_RUNTIME_DLLS:artist_test> $<TARGET_FILE_DIR:artist_test>
      COMMAND_EXPAND_LISTS
   )
endif()

# A prebuilt bundle's DLLs are not in TARGET_RUNTIME_DLLS (see
# cmake/SkiaPrebuilt.cmake and cmake/CairoPrebuilt.cmake), so copy them too.
get_property(skia_dlls GLOBAL PROPERTY ARTIST_SKIA_RUNTIME_DLLS)
get_property(cairo_dlls GLOBAL PROPERTY ARTIST_CAIRO_RUNTIME_DLLS)
list(APPEND skia_dlls ${cairo_dlls})
if (skia_dlls)
   add_custom_command(
      TARGET artist_test POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
         ${skia_dlls} $<TARGET_FILE_DIR:artist_test>
      COMMAND_EXPAND_LISTS
   )
endif()

if (APPLE)
   # x86_64 rasterizes a few drawings a shade differently from arm64 (the
   # same code and OS on one machine, under Rosetta, differ), so each
   # architecture keeps its own goldens.
   if (CMAKE_OSX_ARCHITECTURES)
      list(GET CMAKE_OSX_ARCHITECTURES 0 _golden_arch)
   else()
      set(_golden_arch "${CMAKE_SYSTEM_PROCESSOR}")
   endif()
   if (_golden_arch MATCHES "x86_64|amd64|x64")
      set(_golden_suffix "_x64")
   else()
      set(_golden_suffix "")
   endif()

   if (ARTIST_SKIA)
      set(GOLDEN_PATH macos_golden/skia${_golden_suffix})
   elseif (ARTIST_QUARTZ_2D)
      set(GOLDEN_PATH macos_golden/quartz2d${_golden_suffix})
   elseif (ARTIST_CAIRO)
      set(GOLDEN_PATH macos_golden/cairo${_golden_suffix})
   endif()

   set(GOLDEN_DIR macos_golden)

   # Copy golden files to the binary dir
   file(
      COPY macos_golden
      DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
   )

elseif (MSVC)
   if (ARTIST_SKIA)
      set(GOLDEN_PATH windows_golden/skia)
   elseif (ARTIST_CAIRO)
      set(GOLDEN_PATH windows_golden/cairo)
   elseif (ARTIST_DIRECT2D)
      set(GOLDEN_PATH windows_golden/direct2d)
   endif()

   set(GOLDEN_DIR windows_golden)

   # Copy golden files to the binary dir
   file(
      COPY windows_golden
      DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
   )

elseif (UNIX)
   if (ARTIST_SKIA)
      set(GOLDEN_PATH linux_golden/skia)
   elseif (ARTIST_CAIRO)
      set(GOLDEN_PATH linux_golden/cairo)
   endif()

   set(GOLDEN_DIR linux_golden)

   # Copy golden files to the binary dir
   file(
      COPY linux_golden
      DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
   )

endif()

# Copy results folder to the binary dir
file(
  COPY results
  DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
)

# Copy images folder to the binary dir
file(
  COPY images
  DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
)

# Copy text inputs (novel + source-code sample) to the binary dir
file(
  COPY text
  DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
)

# The recording backend's goldens are journal text, the same on every
# platform, and are read from and bootstrapped into the source tree.
if (ARTIST_RECORDING)
   set(GOLDEN_FULL_PATH ${CMAKE_CURRENT_LIST_DIR}/recording_golden)
else()
   set(GOLDEN_FULL_PATH ${CMAKE_CURRENT_BINARY_DIR}/${GOLDEN_PATH})
endif()

add_definitions(
   -DGOLDEN_PATH="${GOLDEN_FULL_PATH}/"
   -DRESULTS_PATH="${CMAKE_CURRENT_BINARY_DIR}/results/"
   -DIMAGES_PATH="${CMAKE_CURRENT_BINARY_DIR}/images/"
   -DFONTS_PATH="${CMAKE_CURRENT_BINARY_DIR}/resources/fonts/"
   -DTEXT_PATH="${CMAKE_CURRENT_BINARY_DIR}/text/"
)

include(CTest)
add_test(NAME artist_test COMMAND artist_test)

# Non-graphical unit tests (no window / graphics backend required).

# Foundation value types (point, extent, rect, affine_transform, color,
# circle). Asserts the claims made by the reference pages under
# docs/.../pages/foundation/. Links rect.cpp because seven of rect's free
# functions (intersects, union_, intersection, center*, align*) are defined
# there rather than in the header, so it needs the infra header paths too.
add_executable(foundation_test foundation_test.cpp ${CMAKE_CURRENT_LIST_DIR}/../lib/src/artist/rect.cpp)
target_include_directories(foundation_test PRIVATE
   ${CMAKE_CURRENT_LIST_DIR}/../lib/include
   ${CMAKE_CURRENT_LIST_DIR}/../lib/infra/include
)
add_test(NAME foundation_test COMMAND foundation_test)

# Resource search path. Links resources.cpp directly and defines the host's
# init_paths() hook itself, so it needs the infra header paths too.
add_executable(resources_test resources_test.cpp ${CMAKE_CURRENT_LIST_DIR}/../lib/src/artist/resources.cpp)
target_include_directories(resources_test PRIVATE
   ${CMAKE_CURRENT_LIST_DIR}/../lib/include
   ${CMAKE_CURRENT_LIST_DIR}/../lib/infra/include
)
add_test(NAME resources_test COMMAND resources_test)

# Analytic shadows: the blurred coverage of a rectangle, rounded rectangle or
# circle, against a brute-force blur. Links analytic_shadow.cpp directly.
add_executable(analytic_shadow_test analytic_shadow_test.cpp
   ${CMAKE_CURRENT_LIST_DIR}/../lib/src/artist/analytic_shadow.cpp)
target_include_directories(analytic_shadow_test PRIVATE
   ${CMAKE_CURRENT_LIST_DIR}/../lib/include
)
add_test(NAME analytic_shadow_test COMMAND analytic_shadow_test)

add_executable(rope_test rope_test.cpp)
target_include_directories(rope_test PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../lib/include)
add_test(NAME rope_test COMMAND rope_test)

add_executable(paragraph_index_test paragraph_index_test.cpp)
target_include_directories(paragraph_index_test PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../lib/include)
add_test(NAME paragraph_index_test COMMAND paragraph_index_test)

# text_layout stitching test: uses a non-graphical mock paragraph layout but
# includes text_run.hpp, so it needs the artist + infra header paths.
add_executable(text_layout_test text_layout_test.cpp)
target_include_directories(text_layout_test PRIVATE
   ${CMAKE_CURRENT_LIST_DIR}/../lib/include
   ${CMAKE_CURRENT_LIST_DIR}/../lib/infra/include
)
add_test(NAME text_layout_test COMMAND text_layout_test)
