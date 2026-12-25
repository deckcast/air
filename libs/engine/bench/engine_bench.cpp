// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// Benchmarks of the hot paths of the Air engine: the program bus on the audio thread, and the
// Auto DJ pick and the queue times on the control thread.

#include <deckcast/air/gap_killer.hpp>
#include <deckcast/air/program_bus.hpp>
#include <deckcast/air/queue.hpp>
#include <deckcast/air/talk_bus.hpp>
#include <deckcast/air/track.hpp>
#include <deckcast/broadcast/rotation.hpp>

#include <benchmark/benchmark.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {

using namespace dc;
using namespace dc::air;

/// A source that gives a constant value, so the benchmark measures the bus only.
class Constant final : public audio::AudioSource {
public:
    /// Fills the buffer.
    void render(std::span<f32> interleaved, usize /*channels*/) noexcept override {
        std::fill(interleaved.begin(), interleaved.end(), 0.25F);
    }
};

/// Renders blocks of stereo through the bus during a crossfade that never ends, with a cart ducking.
void BM_ProgramBusCrossfade(benchmark::State& state) {
    Constant a;
    Constant b;
    Constant aux;
    ProgramBus bus({&a, &b, &aux}, 48000, 2, 1024);
    bus.set_live(DeckId::a, true);
    bus.start_fade(DeckId::a, DeckId::b, CrossfadeMode::smooth, s64{1} << 40);
    bus.set_aux_active(true);
    const auto frames = static_cast<usize>(state.range(0));
    std::vector<f32> out(frames * 2);
    for (auto _ : state) {
        bus.render(out, 2);
        benchmark::DoNotOptimize(out.data());
    }
    state.SetItemsProcessed(state.iterations() * static_cast<s64>(frames));
}
BENCHMARK(BM_ProgramBusCrossfade)->Arg(256)->Arg(1024);

/// Renders 256 frames through the talk bus with a number of voices on air and a delay of 1 s.
void BM_TalkBus(benchmark::State& state) {
    Constant source;
    TalkBus bus(source, 48000, 2, 20 * 48000);
    bus.set_talk_over_gain(0.25F);
    for (usize i = 0; i < static_cast<usize>(state.range(0)); ++i) {
        bus.channel(i).input().add(source);
        bus.channel(i).set_voice(true);
        bus.channel(i).set_on(true);
    }
    bus.delay().set_target(48000);
    std::vector<f32> out(256 * 2);
    for (auto _ : state) {
        bus.render(out, 2);
        benchmark::DoNotOptimize(out.data());
    }
    state.SetItemsProcessed(state.iterations() * 256);
}
BENCHMARK(BM_TalkBus)->Arg(0)->Arg(1)->Arg(kTalkChannels);

/// Makes a library with 20 categories and a history of the last six hours.
std::vector<Track> library(usize size) {
    std::vector<Track> lib(size);
    for (usize i = 0; i < size; ++i) {
        lib[i].id = i + 1;
        lib[i].artist = "Artist " + std::to_string(i % 2000);
        lib[i].title = "Title " + std::to_string(i);
        lib[i].category = "Cat " + std::to_string(i % 20);
        lib[i].duration_ms = 210000;
    }
    return lib;
}

/// Gives the parts of the songs that the rotation uses.
std::vector<broadcast::RotationItem> items_of(const std::vector<Track>& lib) {
    std::vector<broadcast::RotationItem> items(lib.size());
    std::transform(lib.begin(), lib.end(), items.begin(), rotation_item);
    return items;
}

/// Picks one song from a library, with 100 plays in the history.
void BM_RotationPick(benchmark::State& state) {
    const auto lib = library(static_cast<usize>(state.range(0)));
    broadcast::Rotation rotation;
    rotation.set_library(items_of(lib));
    for (usize i = 0; i < 100; ++i) {
        rotation.record(rotation_item(lib[i * 7 % lib.size()]), static_cast<s64>(i) * 210000);
    }
    const s64 now = 100 * 210000;
    for (auto _ : state) {
        auto pick = rotation.pick(now);
        benchmark::DoNotOptimize(pick);
    }
}
BENCHMARK(BM_RotationPick)->Arg(1000)->Arg(20000);

/// Gives a library to the rotation, as the studio does after each change of the library.
void BM_RotationSetLibrary(benchmark::State& state) {
    const auto lib = library(static_cast<usize>(state.range(0)));
    broadcast::Rotation rotation;
    for (auto _ : state) {
        rotation.set_library(items_of(lib));
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_RotationSetLibrary)->Arg(20000)->Unit(benchmark::kMillisecond);

/// Computes the start times of a queue of 200 items, as the window does on each refresh.
void BM_QueueStartTimes(benchmark::State& state) {
    Queue queue;
    for (const auto& t : library(200)) {
        queue.push_back(t);
    }
    const CrossfadeSettings settings;
    for (auto _ : state) {
        auto times = queue.start_times_ms(5000, settings);
        benchmark::DoNotOptimize(times.data());
    }
}
BENCHMARK(BM_QueueStartTimes);

/// Measures the gap killer on a 4-minute stereo item at 48 kHz with 2 s of silence at each end.
void BM_FindGaps(benchmark::State& state) {
    dc::formats::PcmAudio pcm;
    pcm.sample_rate = 48000;
    pcm.channels = 2;
    const std::size_t frames = 240U * 48000U;
    pcm.samples.assign(frames * 2, 0.0F);
    for (std::size_t f = 2U * 48000U; f < frames - 2U * 48000U; ++f) {
        pcm.samples[f * 2] = (f % 2 == 0) ? 0.1F : -0.1F;
    }
    dc::audio::PcmReader reader(std::move(pcm));
    for (auto _ : state) {
        auto gaps = dc::air::find_gaps(reader, dc::air::GapSettings{});
        benchmark::DoNotOptimize(gaps);
    }
}
BENCHMARK(BM_FindGaps)->Unit(benchmark::kMicrosecond);

}  // namespace
