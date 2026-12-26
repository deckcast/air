// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/live_desk.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <thread>
#include <vector>

namespace dc::air {
namespace {

using broadcast::GuestState;

/// A program without music.
class Silence final : public audio::AudioSource {
public:
    /// Writes zeros.
    void render(std::span<f32> interleaved, usize /*channels*/) noexcept override {
        std::fill(interleaved.begin(), interleaved.end(), 0.0F);
    }
};

/// Gives a host, a guest and a caller, with a delay of 2 s that builds in 8 s.
TalkSettings three_inputs() {
    TalkSettings s;
    for (const TalkKind kind : {TalkKind::host, TalkKind::guest, TalkKind::caller}) {
        TalkInput input;
        input.kind = kind;
        input.name = name_of(kind);
        input.voice = false;
        s.inputs.push_back(input);
    }
    s.delay_ms = 2'000;
    s.dump_ms = 1'000;
    s.stretch_percent = 25;
    return s;
}

struct DeskTest : ::testing::Test {
    Silence program;
    LiveDesk desk{{.backend = audio::Backend::null}, program};
    s64 now{1'000};

    /// Uses the three inputs without a device.
    void SetUp() override {
        ASSERT_TRUE(desk.apply(three_inputs(), now).ok());
        for (usize i = 0; i < desk.size(); ++i) {
            desk.simulate_connection(i, true);
        }
        desk.advance(now);
    }

    /// Sends a constant level into an input and renders the program, in blocks of 10 ms.
    /// @return The last sample of the program.
    f32 play(usize input, f32 level, s64 ms) {
        const std::vector<f32> in(480, level);
        std::vector<f32> out(480 * 2);
        for (s64 done = 0; done < ms; done += 10) {
            now += 10;
            desk.sink(input).capture(in, 1);
            desk.advance(now);
            desk.output().render(out, 2);
        }
        return out.back();
    }
};

/// Checks that a host goes on air at once, and that the audio goes to the program.
TEST_F(DeskTest, HostGoesOnAir) {
    EXPECT_NEAR(play(0, 0.5F, 200), 0.0F, 1e-5F);
    EXPECT_FALSE(desk.mic_live());
    ASSERT_TRUE(desk.set_on(0, true, now).ok());
    EXPECT_TRUE(desk.mic_live());
    EXPECT_NEAR(play(0, 0.5F, 200), 0.5F, 1e-3F);
    desk.set_fader(0, 0.0F);
    EXPECT_NEAR(play(0, 0.5F, 200), 0.0F, 1e-5F);
    EXPECT_EQ(desk.settings().inputs[0].fader, 0.0F);
    ASSERT_TRUE(desk.set_on(0, false, now).ok());
    EXPECT_FALSE(desk.mic_live());
    EXPECT_FALSE(desk.set_on(9, true, now).ok());
}

/// Checks that a guest goes on air only after a producer spoke to the guest.
TEST_F(DeskTest, GuestMustBeReady) {
    EXPECT_EQ(desk.guest(0), nullptr);
    ASSERT_NE(desk.guest(1), nullptr);
    EXPECT_EQ(desk.guest(1)->state, GuestState::waiting);
    EXPECT_EQ(desk.set_on(1, true, now).error().code, ErrorCode::conflict);
    EXPECT_FALSE(desk.on(1));
    ASSERT_TRUE(desk.set_ready(1, now).ok());
    ASSERT_TRUE(desk.describe_guest(1, "Ana R.", "The new bridge", now).ok());
    EXPECT_EQ(desk.guest(1)->state, GuestState::ready);
    EXPECT_EQ(desk.guest(1)->name, "Ana R.");
    ASSERT_TRUE(desk.set_on(1, true, now).ok());
    EXPECT_TRUE(desk.on(1));
    EXPECT_FALSE(desk.mic_live()) << "A guest is not a microphone of the station.";
    EXPECT_FALSE(desk.describe_guest(1, "Other", "", now).ok());
    ASSERT_TRUE(desk.next_guest(1, now).ok());
    EXPECT_FALSE(desk.on(1));
    EXPECT_TRUE(desk.guest(1)->name.empty());
    EXPECT_EQ(desk.guest(1)->state, GuestState::waiting);
    EXPECT_FALSE(desk.set_ready(0, now).ok());
    EXPECT_FALSE(desk.next_guest(0, now).ok());
}

/// Checks that a caller waits for the delay, and that a dump takes the last words off air.
TEST_F(DeskTest, CallerNeedsTheDelay) {
    ASSERT_TRUE(desk.set_ready(2, now).ok());
    EXPECT_EQ(desk.set_on(2, true, now).error().code, ErrorCode::conflict);
    EXPECT_FALSE(desk.dump(now).ok()) << "Without a delay, there is nothing to remove.";
    desk.start_delay(now);
    play(2, 0.0F, 8'500);
    EXPECT_EQ(desk.delay().state(now), broadcast::DelayState::full);
    EXPECT_NEAR(static_cast<f64>(desk.bus().delay().depth()), 96000.0, 1000.0);
    ASSERT_TRUE(desk.set_on(2, true, now).ok());
    EXPECT_NEAR(play(2, 0.5F, 500), 0.0F, 1e-5F) << "The words are in the delay.";
    ASSERT_TRUE(desk.set_on(2, false, now).ok());
    const auto removed = desk.dump(now);
    ASSERT_TRUE(removed.ok());
    EXPECT_EQ(removed.value(), 1'000);
    for (int i = 0; i < 30; ++i) {
        EXPECT_NEAR(play(2, 0.0F, 100), 0.0F, 1e-5F) << "The words must not go on air.";
    }
}

/// Checks that a guest who loses the connection is silent, and goes off air after 15 s.
TEST_F(DeskTest, LostGuestGoesOffAir) {
    ASSERT_TRUE(desk.set_ready(1, now).ok());
    ASSERT_TRUE(desk.set_on(1, true, now).ok());
    desk.simulate_connection(1, false);
    EXPECT_TRUE(desk.advance(now).empty());
    EXPECT_FALSE(desk.on(1));
    desk.simulate_connection(1, true);
    EXPECT_TRUE(desk.advance(now + 5'000).empty());
    EXPECT_TRUE(desk.on(1)) << "The guest came back in time.";
    desk.simulate_connection(1, false);
    desk.advance(now + 6'000);
    const auto lost = desk.advance(now + 22'000);
    ASSERT_EQ(lost.size(), 1U);
    EXPECT_EQ(lost[0], "guest");
    EXPECT_EQ(desk.guest(1)->state, GuestState::invited);
}

/// Checks that the inputs do not change while a channel is on air, but the talk-over gain does.
TEST_F(DeskTest, KeepsTheInputsOnAir) {
    ASSERT_TRUE(desk.set_on(0, true, now).ok());
    TalkSettings s = desk.settings();
    s.talk_over_gain = 0.5F;
    EXPECT_TRUE(desk.apply(s, now).ok());
    EXPECT_TRUE(desk.on(0));
    s.inputs.pop_back();
    EXPECT_EQ(desk.apply(s, now).error().code, ErrorCode::conflict);
    EXPECT_EQ(desk.size(), 3U);
    ASSERT_TRUE(desk.set_on(0, false, now).ok());
    EXPECT_TRUE(desk.apply(s, now).ok());
    EXPECT_EQ(desk.size(), 2U);
}

/// Checks that a new length of the delay starts when the delay is off.
TEST_F(DeskTest, NewDelayStartsWhenOff) {
    desk.start_delay(now);
    now += 10'000;
    TalkSettings s = desk.settings();
    s.delay_ms = 5'000;
    ASSERT_TRUE(desk.apply(s, now).ok());
    EXPECT_EQ(desk.delay().settings().target_ms, 2'000);
    desk.leave_delay(now);
    desk.advance(now + 20'000);
    EXPECT_EQ(desk.delay().settings().target_ms, 5'000);
}

/// Checks that inputs with the same device share it, and that a wrong device gives a problem.
TEST(LiveDesk, OpensDevices) {
    Silence program;
    LiveDesk desk({.backend = audio::Backend::null}, program);
    TalkSettings s = three_inputs();
    s.headphones = true;
    s.inputs[2].device_id = "not hex";
    ASSERT_TRUE(desk.apply(s, 0).ok());
    EXPECT_FALSE(desk.connected(0));
    EXPECT_FALSE(desk.set_on(0, true, 0).ok());
    EXPECT_FALSE(desk.connect().ok());
    EXPECT_TRUE(desk.connected(0));
    EXPECT_TRUE(desk.connected(1));
    EXPECT_FALSE(desk.connected(2));
    EXPECT_TRUE(desk.problem(0).empty());
    EXPECT_FALSE(desk.problem(2).empty());
    EXPECT_TRUE(desk.set_on(0, true, 0).ok());
}

/// Changes the desk while the audio threads of the program, the inputs and the headphones run. The thread sanitizer
/// finds a race here.
TEST(LiveDesk, ChangesWhileTheAudioRuns) {
    Silence program;
    LiveDesk desk({.backend = audio::Backend::null}, program);
    TalkSettings s = three_inputs();
    s.inputs.pop_back();
    s.headphones = true;
    audio::OutputConfig config;
    config.backend = audio::Backend::null;
    config.sample_rate = 48000;
    auto output = audio::AudioOutput::open(config, desk.output());
    ASSERT_TRUE(output.ok()) << output.error().message;
    ASSERT_TRUE(output.value()->start().ok());
    for (s64 round = 0; round < 6; ++round) {
        s.inputs[0].first_channel = static_cast<u32>(round % 2);
        const s64 now = 1'000 + round * 1'000;
        ASSERT_TRUE(desk.apply(s, now).ok());
        ASSERT_TRUE(desk.connect().ok());
        ASSERT_TRUE(desk.set_on(0, true, now).ok());
        desk.start_delay(now);
        for (s64 i = 0; i < 10; ++i) {
            desk.advance(now + i * 50);
            desk.set_fader(0, static_cast<f32>(i) / 10.0F);
            desk.set_listen(1, i % 2 == 0);
            std::this_thread::sleep_for(std::chrono::milliseconds(3));
        }
        EXPECT_TRUE(desk.dump(now + 600).ok());
        ASSERT_TRUE(desk.set_on(0, false, now).ok());
    }
    EXPECT_TRUE(output.value()->stop().ok());
}

}  // namespace
}  // namespace dc::air
