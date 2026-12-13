# SPDX-License-Identifier: MIT
#
# Tajfun: an analog-style mono synth for the TORAIZ SP-16, built on the sp16plugins template.
#
#   Desktop:  cmake -S . -B build && cmake --build build
#   The unit: cmake -S . -B build-unit -DCMAKE_TOOLCHAIN_FILE=cmake/sp16plugins-unit.cmake && cmake --build build-unit
cmake_minimum_required(VERSION 3.16)
project(tajfun VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

include(cmake/sp16plugins.cmake)

# The one .clap file. Projects may store its name (SPEC 1, Format and binary): keep it in every release.
sp16plugins_add_plugin(tajfun
  src/entry.cpp
  src/plugin_base.cpp
  src/canvas.cpp
  src/gfx.cpp
  src/panelfont.cpp
  src/tajfun.cpp
  src/tajfun_fx.cpp
  src/tajfun_screen.cpp
  src/presets.cpp)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(tajfun PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# Desktop tools (not shipped): tajfun-render plays notes or presets into a WAV file and draws the page into a PPM
# image; tools/check-presets.sh renders every preset with it.
if(NOT CMAKE_CROSSCOMPILING AND NOT WIN32)
  add_executable(tajfun-render tools/render.cpp)
  target_include_directories(tajfun-render SYSTEM PRIVATE "${CLAP_INCLUDE_DIR}")
  target_include_directories(tajfun-render PRIVATE "${SP16PLUGINS_INCLUDE_DIR}")
  target_link_libraries(tajfun-render PRIVATE ${CMAKE_DL_LIBS})
endif()

# ctest runs the conformance kit's checker on the plug-in when you tell CMake where it is:
#   cmake -S . -B build -DSP16PLUGINS_CHECK=/path/to/sp16plugins-check
set(SP16PLUGINS_CHECK "" CACHE FILEPATH "The conformance kit's sp16plugins-check, to run it with ctest")
if(SP16PLUGINS_CHECK)
  enable_testing()
  if(APPLE)
    set(_clap "$<TARGET_BUNDLE_DIR:tajfun>")
  else()
    set(_clap "$<TARGET_FILE:tajfun>")
  endif()
  add_test(NAME sp16plugins-check COMMAND ${SP16PLUGINS_CHECK} -j 3 ${_clap})
endif()
