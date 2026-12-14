# SPDX-License-Identifier: GPL-3.0-or-later
# air_catalog: Air's part of the shared DeckCast database. It reads the tracks, their tags and their
# cue markers from the music library, writes the changes of the song information editor and logs
# each play, so the other DeckCast programs see the same data.

air_add_library(catalog
  SOURCES
    src/catalog.cpp
    src/catalog_schema.cpp
  DEPS
    deckcast::air_engine
    deckcast::db
    deckcast::library
  TESTS
    tests/catalog_test.cpp
  BENCHMARKS
    bench/catalog_bench.cpp)
