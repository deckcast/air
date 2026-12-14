// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/gap_killer.hpp>

#include <gtest/gtest.h>

namespace dc::air {
namespace {

/// Makes stereo audio at 48 kHz: silence, then a tone at -20 dBFS, then silence.
audio::PcmReader audio_with_gaps(s64 lead_ms, s64 sound_ms, s64 tail_ms) {
    formats::PcmAudio pcm;
    pcm.sample_rate = 48000;
    pcm.channels = 2;
    const auto frames = [](s64 ms) { return static_cast<usize>(ms * 48); };
    pcm.samples.assign(frames(lead_ms + sound_ms + tail_ms) * 2, 0.0F);
    for (usize f = frames(lead_ms); f < frames(lead_ms + sound_ms); ++f) {
        pcm.samples[f * 2] = (f % 2 == 0) ? 0.1F : -0.1F;
        pcm.samples[f * 2 + 1] = 0.0001F;  // Noise below the threshold.
    }
    return audio::PcmReader(std::move(pcm));
}

/// Checks GapKiller: finds both gaps.
TEST(GapKiller, FindsBothGaps) {
    auto reader = audio_with_gaps(500, 2000, 1500);
    const auto gaps = find_gaps(reader, GapSettings{});
    ASSERT_TRUE(gaps.ok()) << gaps.error().message;
    EXPECT_EQ(gaps.value().lead_ms, 500);
    EXPECT_EQ(gaps.value().tail_ms, 1500);
    // The reader is back at the start.
    std::vector<f32> first(2);
    EXPECT_EQ(reader.read(first).value(), 1U);
}

/// Checks GapKiller: the windows limit the gaps.
TEST(GapKiller, WindowsLimitTheGaps) {
    auto reader = audio_with_gaps(5000, 1000, 15000);
    const auto gaps = find_gaps(reader, GapSettings{true, -48.0F, 3000, 10000});
    ASSERT_TRUE(gaps.ok());
    EXPECT_EQ(gaps.value().lead_ms, 3000);
    EXPECT_EQ(gaps.value().tail_ms, 10000);
}

/// Checks GapKiller: no gaps in audio that starts and ends with sound.
TEST(GapKiller, NoGaps) {
    auto reader = audio_with_gaps(0, 3000, 0);
    const auto gaps = find_gaps(reader, GapSettings{});
    ASSERT_TRUE(gaps.ok());
    EXPECT_EQ(gaps.value().lead_ms, 0);
    EXPECT_EQ(gaps.value().tail_ms, 0);
}

/// Checks GapKiller: apply keeps the markers that are set.
TEST(GapKiller, ApplyKeepsMarkers) {
    Track t;
    apply_gaps(t, Gaps{400, 1200}, 10000);
    EXPECT_EQ(t.cue_in_ms, 400);
    EXPECT_EQ(t.cue_out_ms, 8800);
    Track set;
    set.cue_in_ms = 100;
    set.cue_out_ms = 9000;
    apply_gaps(set, Gaps{400, 1200}, 10000);
    EXPECT_EQ(set.cue_in_ms, 100);
    EXPECT_EQ(set.cue_out_ms, 9000);
    Track silent;
    apply_gaps(silent, Gaps{3000, 10000}, 5000);
    EXPECT_EQ(silent.cue_in_ms, 0);
    EXPECT_EQ(silent.cue_out_ms, 0);
}

}  // namespace
}  // namespace dc::air
