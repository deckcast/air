// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/talk_bus.hpp>
#include <deckcast/air/talk_settings.hpp>
#include <deckcast/testing/alloc_guard.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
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

struct TalkBusTest : ::testing::Test {
    Constant program{0.4F};
    Constant mic{0.1F};
    TalkBus bus{program, 48000, 2, 48000, 256};

    /// Renders some audio and gives the last sample of a source.
    static f32 last_of(audio::AudioSource& source, usize frames) {
        std::vector<f32> out(frames * 2);
        source.render(out, 2);
        return out.back();
    }

    /// Renders the program for one second, and gives its last sample.
    f32 run() { return last_of(bus, 48000); }

    /// Gives the headphone mix. It renders in small blocks, because the headphone buffer is short.
    f32 headphones() {
        f32 last = 0.0F;
        for (int i = 0; i < 100; ++i) {
            last_of(bus, 256);
            last = last_of(bus.headphones(), 256);
        }
        return last;
    }
};

/// Checks that the program goes through without a change while all channels are off.
TEST_F(TalkBusTest, ProgramOnly) {
    ASSERT_TRUE(bus.channel(0).input().add(mic));
    EXPECT_NEAR(run(), 0.4F, 1e-5F);
    EXPECT_NEAR(bus.channel(0).level(0), 0.1F, 0.001F) << "The meter shows the input before it is on air.";
}

/// Checks that a channel on air adds its audio with the fader, and that the music goes down and up.
TEST_F(TalkBusTest, TalkOver) {
    bus.set_talk_over_gain(0.25F);
    ASSERT_TRUE(bus.channel(0).input().add(mic));
    bus.channel(0).set_fader(0.5F);
    bus.channel(0).set_on(true);
    EXPECT_NEAR(run(), 0.4F * 0.25F + 0.1F * 0.5F, 1e-4F);
    bus.channel(0).set_on(false);
    EXPECT_NEAR(run(), 0.4F, 1e-4F);
}

/// Checks that the presenter does not hear the own microphone, but hears a guest, also before the air.
TEST_F(TalkBusTest, Headphones) {
    ASSERT_TRUE(bus.channel(0).input().add(mic));
    bus.channel(0).set_in_headphones(false);
    bus.channel(0).set_on(true);
    EXPECT_NEAR(headphones(), 0.4F, 1e-3F);
    bus.channel(0).set_on(false);

    Constant guest{0.2F};
    ASSERT_TRUE(bus.channel(1).input().add(guest));
    EXPECT_NEAR(headphones(), 0.4F, 1e-3F);
    bus.channel(1).set_listen(true);
    EXPECT_NEAR(headphones(), 0.6F, 1e-3F);
    EXPECT_NEAR(run(), 0.4F, 1e-4F) << "Listen does not put the guest on air.";
    bus.channel(1).set_on(true);
    EXPECT_NEAR(headphones(), 0.6F, 1e-3F) << "The guest is not in the mix two times.";
}

/// Checks that music at full level does not change while nobody speaks.
TEST_F(TalkBusTest, FullLevelMusicStays) {
    Constant full{1.0F};
    TalkBus loud_bus(full, 48000, 2, 48000);
    EXPECT_NEAR(last_of(loud_bus, 48000), 1.0F, 1e-6F);
}

/// Checks that the mix never goes above 0 dBFS.
TEST_F(TalkBusTest, Limits) {
    Constant loud{0.9F};
    ASSERT_TRUE(bus.channel(0).input().add(loud));
    bus.channel(0).set_on(true);
    EXPECT_LE(run(), 1.0F);
    EXPECT_GT(run(), 0.99F);
}

/// Checks that the program goes out late, and that the headphones do not.
TEST_F(TalkBusTest, DelaysTheProgramOnly) {
    bus.delay().set_target(24000);
    for (int i = 0; i < 4; ++i) {
        run();
    }
    EXPECT_NEAR(static_cast<f64>(bus.delay().depth()), 24000.0, 130.0);
    ASSERT_TRUE(bus.channel(0).input().add(mic));
    bus.channel(0).set_on(true);
    EXPECT_NEAR(last_of(bus, 12000), 0.4F, 1e-3F) << "The microphone is not on air yet.";
    EXPECT_NEAR(run(), 0.5F, 1e-3F);
}

/// Checks that the audio thread does not allocate.
TEST_F(TalkBusTest, DoesNotAllocate) {
    ASSERT_TRUE(bus.channel(0).input().add(mic));
    bus.channel(0).set_voice(true);
    bus.channel(0).set_listen(true);
    std::vector<f32> out(1024 * 2);
    const testing::AllocGuard guard;
    for (int i = 0; i < 50; ++i) {
        bus.channel(0).set_on(i % 4 < 2);
        bus.delay().set_target(static_cast<usize>(i) * 50);
        bus.render(out, 2);
    }
    EXPECT_EQ(guard.count(), 0U);
}

/// Checks that the fader is silent at the bottom, 0 dB at 0.75 and +10 dB at the top.
TEST(TalkSettingsTest, FaderScale) {
    EXPECT_EQ(fader_gain(0.0F), 0.0F);
    EXPECT_NEAR(fader_gain(0.75F), 1.0F, 1e-4F);
    EXPECT_NEAR(fader_gain(1.0F), 3.1623F, 1e-3F);
    for (int i = 1; i <= 100; ++i) {
        EXPECT_GT(fader_gain(static_cast<f32>(i) / 100.0F), fader_gain(static_cast<f32>(i - 1) / 100.0F));
    }
}

/// Checks the limits of the settings.
TEST(TalkSettingsTest, Check) {
    TalkSettings s;
    EXPECT_TRUE(check(s).ok());
    EXPECT_EQ(delay_settings(s).build_ms, 500'000);
    s.dump_ms = s.delay_ms + 1;
    EXPECT_FALSE(check(s).ok());
    s = {};
    s.delay_ms = kMaxDelayMs + 1;
    EXPECT_FALSE(check(s).ok());
    s = {};
    s.stretch_percent = 0;
    EXPECT_FALSE(check(s).ok());
    s = {};
    s.inputs.resize(1);
    EXPECT_FALSE(check(s).ok());
    s.inputs[0].name = "Host";
    EXPECT_TRUE(check(s).ok());
    s.inputs.push_back(s.inputs[0]);
    EXPECT_FALSE(check(s).ok());
}

}  // namespace
}  // namespace dc::air
