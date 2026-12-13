// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/program_bus.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

namespace dc::air {
namespace {

/// A source that gives a constant value on all channels.
class Constant final : public audio::AudioSource {
public:
    /// Makes the source.
    explicit Constant(f32 value) : value_(value) {}
    /// Fills the buffer with the value.
    void render(std::span<f32> interleaved, usize /*channels*/) noexcept override {
        std::fill(interleaved.begin(), interleaved.end(), value_);
    }

private:
    f32 value_;
};

/// Renders frames of stereo and gives the last sample of the left channel.
f32 run(ProgramBus& bus, usize frames) {
    std::vector<f32> out(frames * 2);
    bus.render(out, 2);
    return out[out.size() - 2];
}

struct BusTest : ::testing::Test {
    Constant a{0.1F};
    Constant b{0.01F};
    Constant aux{0.001F};
    ProgramBus bus{{&a, &b, &aux}, 48000, 2, 256};
};

/// Checks BusTest: only aux is live at start.
TEST_F(BusTest, OnlyAuxIsLiveAtStart) {
    EXPECT_NEAR(run(bus, 512), 0.001F, 1e-6F);
}

/// Checks BusTest: live deck plays.
TEST_F(BusTest, LiveDeckPlays) {
    ASSERT_TRUE(bus.set_live(DeckId::a, true));
    EXPECT_NEAR(run(bus, 512), 0.101F, 1e-6F);
}

/// Checks BusTest: cut switches at once.
TEST_F(BusTest, CutSwitchesAtOnce) {
    bus.set_live(DeckId::a, true);
    run(bus, 256);
    bus.start_fade(DeckId::a, DeckId::b, CrossfadeMode::cut, 4800);
    EXPECT_FALSE(bus.fading());
    EXPECT_NEAR(run(bus, 256), 0.011F, 1e-6F);
}

/// Checks BusTest: linear fade is sample accurate.
TEST_F(BusTest, LinearFadeIsSampleAccurate) {
    bus.set_live(DeckId::a, true);
    run(bus, 256);
    bus.start_fade(DeckId::a, DeckId::b, CrossfadeMode::linear, 1000);
    EXPECT_TRUE(bus.fading());
    // After 500 frames, both gains are about 0.5.
    std::vector<f32> out(500 * 2);
    bus.render(out, 2);
    EXPECT_NEAR(out[out.size() - 2], 0.5F * 0.1F + 0.5F * 0.01F + 0.001F, 2e-4F);
    run(bus, 600);
    EXPECT_FALSE(bus.fading());
    EXPECT_NEAR(run(bus, 64), 0.011F, 1e-6F);
}

/// Checks BusTest: aux ducks program.
TEST_F(BusTest, AuxDucksProgram) {
    bus.set_live(DeckId::a, true);
    bus.set_duck_gain(0.5F);
    bus.set_aux_active(true);
    run(bus, 256);
    EXPECT_NEAR(run(bus, 256), 0.05F + 0.001F, 1e-6F);
    bus.set_aux_active(false);
    run(bus, 256);
    EXPECT_NEAR(run(bus, 256), 0.101F, 1e-6F);
}

/// Checks BusTest: fader sets level.
TEST_F(BusTest, FaderSetsLevel) {
    bus.set_live(DeckId::a, true);
    bus.set_fader(DeckId::a, 0.0F);
    run(bus, 256);
    EXPECT_NEAR(run(bus, 256), 0.001F, 1e-6F);
}

/// Checks BusTest: meters see the decks.
TEST_F(BusTest, MetersSeeTheDecks) {
    bus.set_live(DeckId::a, true);
    run(bus, 4800);
    EXPECT_GT(bus.level(DeckId::a, 0), bus.level(DeckId::b, 0));
    EXPECT_GT(bus.program_level(0), 0.0F);
    EXPECT_EQ(bus.frames_rendered(), 4800U);
}

/// Checks BusTest: wrong channel count is silent.
TEST_F(BusTest, WrongChannelCountIsSilent) {
    bus.set_live(DeckId::a, true);
    std::vector<f32> out(300, 1.0F);
    bus.render(out, 3);
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](f32 v) { return v == 0.0F; }));
}

}  // namespace
}  // namespace dc::air
