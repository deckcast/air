// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/crossfade.hpp>

#include <gtest/gtest.h>

#include <cmath>

namespace dc::air {
namespace {

/// Makes a track of 3 minutes.
Track song() {
    Track t;
    t.duration_ms = 180000;
    return t;
}

/// Checks Crossfade: cut gives full incoming at once.
TEST(Crossfade, CutGivesFullIncomingAtOnce) {
    const auto [out, in] = transition_gains(CrossfadeMode::cut, 0.0F);
    EXPECT_FLOAT_EQ(out, 0.0F);
    EXPECT_FLOAT_EQ(in, 1.0F);
}

/// Checks Crossfade: smooth keeps power constant.
TEST(Crossfade, SmoothKeepsPowerConstant) {
    for (float t = 0.0F; t <= 1.0F; t += 0.125F) {
        const auto [out, in] = transition_gains(CrossfadeMode::smooth, t);
        EXPECT_NEAR(out * out + in * in, 1.0F, 1e-4F) << t;
    }
}

/// Checks Crossfade: linear is half at middle.
TEST(Crossfade, LinearIsHalfAtMiddle) {
    const auto [out, in] = transition_gains(CrossfadeMode::linear, 0.5F);
    EXPECT_NEAR(out, 0.5F, 1e-5F);
    EXPECT_NEAR(in, 0.5F, 1e-5F);
}

/// Checks Crossfade: start is end minus duration.
TEST(Crossfade, StartIsEndMinusDuration) {
    CrossfadeSettings s;
    s.duration_ms = 5000;
    EXPECT_EQ(transition_start_ms(song(), s), 175000);
    EXPECT_EQ(transition_length_ms(song(), s), 5000);
}

/// Checks Crossfade: outro marker wins.
TEST(Crossfade, OutroMarkerWins) {
    Track t = song();
    t.outro_ms = 170000;
    CrossfadeSettings s;
    EXPECT_EQ(transition_start_ms(t, s), 170000);
    EXPECT_EQ(transition_length_ms(t, s), 4000);
    s.use_outro_markers = false;
    EXPECT_EQ(transition_start_ms(t, s), 176000);
}

/// Checks Crossfade: cue out is the end.
TEST(Crossfade, CueOutIsTheEnd) {
    Track t = song();
    t.cue_out_ms = 150000;
    CrossfadeSettings s;
    s.mode = CrossfadeMode::cut;
    EXPECT_EQ(transition_start_ms(t, s), 150000);
    EXPECT_EQ(transition_length_ms(t, s), 0);
}

/// Checks Crossfade: short track starts at cue in.
TEST(Crossfade, ShortTrackStartsAtCueIn) {
    Track t;
    t.duration_ms = 2000;
    t.cue_in_ms = 500;
    CrossfadeSettings s;
    s.duration_ms = 10000;
    EXPECT_EQ(transition_start_ms(t, s), 500);
    EXPECT_EQ(transition_length_ms(t, s), 1500);
}

/// Checks Crossfade: names.
TEST(Crossfade, Names) {
    EXPECT_EQ(to_string(CrossfadeMode::cut), "Cut");
    EXPECT_EQ(to_string(CrossfadeMode::linear), "Linear");
    EXPECT_EQ(to_string(CrossfadeMode::smooth), "Smooth");
}

}  // namespace
}  // namespace dc::air
