# SPDX-License-Identifier: GPL-3.0-or-later
# Top-level build file for DeckCast Air, the broadcast and radio automation program of the DeckCast suite.
cmake_minimum_required(VERSION 3.25)

project(deckcast-air
  VERSION 0.1.0
  DESCRIPTION "DeckCast Air: radio automation, live assist and streaming"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The shared presets of core set the defaults of these options (cmake/presets/app-presets.json).
include(external/core/cmake/AppOptions.cmake)
dc_app_option(AIR_BUILD_TESTS TESTS "Build the GoogleTest executables of Air" ON)
dc_app_option(AIR_BUILD_BENCHMARKS BENCHMARKS "Build the Google Benchmark executables of Air" OFF)
dc_app_option(AIR_BUILD_APP APP "Build the Air window program" ON)

# Core is a git submodule. Its own tests, benchmarks and examples are not built here: core's CI
# runs them. Its options are set as normal variables, which its option() calls keep (CMP0077).
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/external/core/CMakeLists.txt")
  message(FATAL_ERROR "external/core is empty. Run: git submodule update --init --recursive")
endif()
set(DC_BUILD_TESTS OFF)
set(DC_BUILD_BENCHMARKS OFF)
set(DC_BUILD_EXAMPLES OFF)
set(DC_BUILD_UI ${AIR_BUILD_APP})
# Only the core libraries that Air uses. CMake adds the libraries that they need (dc_library adds
# dc_db and dc_tags).
set(DC_LIBRARIES "audio;broadcast;client;dsp;media;net;library")
if(AIR_BUILD_APP)
  list(APPEND DC_LIBRARIES ui app)
endif()
# The decks read audio files through dc_media (FFmpeg). dc_client and dc_net (libcurl)
# connect to the media server (DeckCast Keep) and to the station server (DeckCast Backline).
set(DC_WITH_FFMPEG ON)
set(DC_WITH_NET ON)
add_subdirectory(external/core EXCLUDE_FROM_ALL)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake" "${PROJECT_SOURCE_DIR}/external/core/cmake")
include(AirDependencies)
include(AirLibrary)

if(AIR_BUILD_TESTS)
  enable_testing()
  include(GoogleTest)
  # The allocation counter of core. Core makes its own target only when it builds its tests.
  add_library(air_testing STATIC external/core/libs/testing/src/alloc_guard.cpp)
  target_include_directories(air_testing PUBLIC external/core/libs/testing/include)
  target_link_libraries(air_testing PUBLIC deckcast::base)
endif()

add_subdirectory(libs/engine)
add_subdirectory(libs/catalog)
if(AIR_BUILD_APP)
  add_subdirectory(app)
endif()

# The About data: the version, the repository, the licence text and the third-party components with their notices.
# See external/core/docs/about.md.
if(AIR_BUILD_APP)
  dc_add_about(deckcast-air
    FUNCTION dc::air::about_info
    PRODUCT "DeckCast Air"
    VERSION ${PROJECT_VERSION}
    DESCRIPTION "Radio automation, live assist and streaming"
    REPOSITORY https://github.com/deckcast/air
    LICENSE GPL-3.0-or-later
    LICENSE_FILE ${PROJECT_SOURCE_DIR}/LICENSE)
  # The app icon in the program file, the app bundle and the Linux menu. See external/core/docs/app-icons.md.
  dc_add_app_icon(deckcast-air
    PRODUCT air
    VERSION ${PROJECT_VERSION}
    COMMENT "Radio automation, live assist and streaming")
  # macOS asks the person before the program can use a microphone.
  dc_use_microphone(deckcast-air "Air uses the microphone to put you and your guests on air.")
endif()
