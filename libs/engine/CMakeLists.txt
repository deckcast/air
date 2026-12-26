# SPDX-License-Identifier: GPL-3.0-or-later
# air_engine: the playout engine of Air. It has no UI, so the window program, the tests and a later
# headless engine use the same code.

air_add_library(engine
  SOURCES
    src/backline.cpp
    src/crossfade.cpp
    src/gap_killer.cpp
    src/keep_link.cpp
    src/live_desk.cpp
    src/media_resolver.cpp
    src/program_bus.cpp
    src/queue.cpp
    src/settings.cpp
    src/station_link.cpp
    src/studio.cpp
    src/talk_bus.cpp
    src/talk_settings.cpp
  DEPS
    deckcast::audio
    deckcast::broadcast
    deckcast::client
    deckcast::dsp
    deckcast::net
  PRIVATE_DEPS
    nlohmann_json::nlohmann_json
  TESTS
    tests/backline_test.cpp
    tests/crossfade_test.cpp
    tests/gap_killer_test.cpp
    tests/live_desk_test.cpp
    tests/media_resolver_test.cpp
    tests/program_bus_test.cpp
    tests/queue_test.cpp
    tests/settings_test.cpp
    tests/studio_test.cpp
    tests/talk_bus_test.cpp
  TEST_DEPS
    air_testing
  BENCHMARKS
    bench/engine_bench.cpp)
