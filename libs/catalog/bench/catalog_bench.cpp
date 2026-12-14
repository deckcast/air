// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/catalog.hpp>

#include <benchmark/benchmark.h>

#include <string>

namespace {

/// Makes a catalog in memory with a number of tracks, each with four Air markers.
std::unique_ptr<dc::air::Catalog> filled_catalog(int count) {
    auto catalog = std::move(dc::air::Catalog::open_memory()).value();
    for (int i = 0; i < count; ++i) {
        dc::library::Track t;
        t.path = "/music/" + std::to_string(i) + ".flac";
        t.title = "Title " + std::to_string(i);
        t.artist = "Artist " + std::to_string(i % 300);
        t.genre = "Pop";
        t.length_ms = 200000;
        const auto id = catalog->library().add_track(t).value();
        dc::air::Track markers;
        markers.cue_in_ms = 100;
        markers.intro_ms = 9000;
        markers.outro_ms = 190000;
        markers.cue_out_ms = 199000;
        std::vector<dc::library::Cue> cues;
        dc::air::markers_to_cues(markers, cues);
        (void)catalog->library().set_cues(id, cues);
    }
    return catalog;
}

/// Measures how long Air takes to read all the tracks of the library at start.
void BM_CatalogTracks(benchmark::State& state) {
    auto catalog = filled_catalog(static_cast<int>(state.range(0)));
    for (auto _ : state) {
        auto tracks = catalog->tracks();
        benchmark::DoNotOptimize(tracks);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}
BENCHMARK(BM_CatalogTracks)->Arg(1000)->Arg(10000)->Unit(benchmark::kMillisecond);

/// Measures the save of the song information editor.
void BM_CatalogSave(benchmark::State& state) {
    auto catalog = filled_catalog(1000);
    auto track = std::move(*catalog->find(500).value());
    for (auto _ : state) {
        track.cue_in_ms = (track.cue_in_ms + 1) % 1000;
        benchmark::DoNotOptimize(catalog->save(track));
    }
}
BENCHMARK(BM_CatalogSave)->Unit(benchmark::kMicrosecond);

/// Measures the play log, which runs at the start of each item.
void BM_CatalogRecordPlay(benchmark::State& state) {
    auto catalog = filled_catalog(1000);
    const auto track = std::move(*catalog->find(42).value());
    dc::s64 at = 1'700'000'000'000;
    for (auto _ : state) {
        benchmark::DoNotOptimize(catalog->record_play(track, at++));
    }
}
BENCHMARK(BM_CatalogRecordPlay)->Unit(benchmark::kMicrosecond);

/// Measures the read of the recent plays at start, which fills the history of the rotation.
void BM_CatalogPlaysSince(benchmark::State& state) {
    auto catalog = filled_catalog(1000);
    const auto track = std::move(*catalog->find(42).value());
    for (dc::s64 i = 0; i < state.range(0); ++i) {
        (void)catalog->record_play(track, 1'000 + i);
    }
    for (auto _ : state) {
        auto plays = catalog->plays_since(0, 10000);
        benchmark::DoNotOptimize(plays);
    }
    state.SetItemsProcessed(state.iterations() * state.range(0));
}
BENCHMARK(BM_CatalogPlaysSince)->Arg(500)->Arg(5000)->Unit(benchmark::kMicrosecond);

}  // namespace
