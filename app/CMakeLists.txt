# SPDX-License-Identifier: GPL-3.0-or-later
# deckcast-air: the window program.

add_library(air_app STATIC connections_page.cpp live_talk.cpp main_window.cpp media.cpp talk_page.cpp)
target_include_directories(air_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(air_app PUBLIC deckcast::air_engine deckcast::air_catalog deckcast::app deckcast::ui deckcast::net)
dc_set_warnings(air_app)

add_executable(deckcast-air WIN32 main.cpp)
target_link_libraries(deckcast-air PRIVATE air_app)
dc_set_warnings(deckcast-air)
if(MSVC)
  # The WIN32 program starts at main(), as on the other systems.
  target_link_options(deckcast-air PRIVATE /ENTRY:mainCRTStartup)
endif()

if(AIR_BUILD_TESTS)
  add_executable(air_app_tests tests/connections_page_test.cpp tests/main_window_test.cpp tests/media_test.cpp
    tests/talk_page_test.cpp)
  target_link_libraries(air_app_tests PRIVATE air_app GTest::gtest_main)
  dc_set_warnings(air_app_tests)
  gtest_discover_tests(air_app_tests PROPERTIES LABELS unit)
endif()
