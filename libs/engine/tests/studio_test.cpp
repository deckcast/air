// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/studio.hpp>
#include <deckcast/base/path.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <thread>
#include <vector>

namespace dc::air {
namespace {

/// Gives the file name as the path. The opener makes the audio from the name.
class NameResolver final : public MediaResolver {
public:
    /// A name that starts with "missing" is not found.
    Result<std::filesystem::path> resolve(const Track& track) override {
        if (path_to_utf8(track.file).rfind("missing", 0) == 0) {
            return Error{ErrorCode::not_found, "No such file."};
        }
        return track.file;
    }
};

/// Makes stereo audio of a constant value. The file name is the length in ms.
Result<std::unique_ptr<audio::FrameReader>> open_tone(const std::filesystem::path& file, u32 rate, u16 channels) {
    formats::PcmAudio pcm;
    pcm.sample_rate = rate;
    pcm.channels = channels;
    const usize frames = std::stoul(path_to_utf8(file)) * rate / 1000;
    pcm.samples.assign(frames * channels, 0.25F);
    return std::unique_ptr<audio::FrameReader>(std::make_unique<audio::PcmReader>(std::move(pcm)));
}

/// Makes a track. The duration stays 0, so the studio reads it from the file.
Track item(const std::string& title, s64 ms) {
    Track t;
    t.id = static_cast<u64>(ms) + title.size();
    t.title = title;
    t.artist = "Artist " + title;
    t.file = std::to_string(ms);
    return t;
}

struct StudioTest : ::testing::Test {
    NameResolver resolver;
    Studio studio{StudioConfig{48000, 2, 1024, 8192}, resolver, open_tone};
    s64 now{0};
    std::vector<std::string> log;

    /// Renders 10 ms of audio, gives the loaders time, and runs the automation.
    void step() {
        std::vector<f32> out(480 * 2);
        studio.output().render(out, 2);
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        now += 10;
        studio.tick(now);
        for (auto& m : studio.take_messages()) {
            log.push_back(std::move(m));
        }
    }

    /// Steps until the condition is true, for at most a number of steps.
    template <class F>
    bool until(F condition, int steps = 3000) {
        for (int i = 0; i < steps; ++i) {
            if (condition()) {
                return true;
            }
            studio.wait_for_loader();
            step();
        }
        return condition();
    }
};

/// Checks StudioTest: auto plays the queue with transitions.
TEST_F(StudioTest, AutoPlaysTheQueueWithTransitions) {
    studio.set_crossfade(CrossfadeSettings{CrossfadeMode::linear, 200, true});
    studio.queue().push_back(item("one", 1000));
    studio.queue().push_back(item("two", 600));
    studio.set_auto(true);
    ASSERT_TRUE(
        until([&] { return studio.on_air() == DeckId::a && studio.view(DeckId::a).state == DeckState::playing; }));
    EXPECT_EQ(studio.view(DeckId::a).track->title, "one");
    EXPECT_EQ(studio.view(DeckId::a).track->duration_ms, 1000);
    // Deck B takes the next item while A plays, and starts at A's transition point (800 ms).
    ASSERT_TRUE(until([&] { return studio.view(DeckId::b).state == DeckState::ready; }));
    ASSERT_TRUE(until([&] { return studio.on_air() == DeckId::b; }));
    EXPECT_GE(studio.view(DeckId::b).track ? 1 : 0, 1);
    // A fades out, then unloads.
    ASSERT_TRUE(until([&] { return studio.view(DeckId::a).state == DeckState::empty; }));
    ASSERT_TRUE(until([&] { return studio.view(DeckId::b).state == DeckState::empty; }));
    ASSERT_GE(log.size(), 2U);
    EXPECT_EQ(log[0], "On air: Artist one - one");
    EXPECT_EQ(log[1], "On air: Artist two - two");
}

/// Checks StudioTest: cart plays on aux and ends.
TEST_F(StudioTest, CartPlaysOnAuxAndEnds) {
    ASSERT_TRUE(studio.play_cart(item("cart", 300)).ok());
    ASSERT_TRUE(until([&] { return studio.view(DeckId::aux).state == DeckState::playing; }));
    ASSERT_TRUE(until([&] { return studio.view(DeckId::aux).state == DeckState::empty; }));
}

/// Checks StudioTest: load failure is logged.
TEST_F(StudioTest, LoadFailureIsLogged) {
    Track t = item("x", 100);
    t.file = "missing.mp3";
    ASSERT_TRUE(studio.cue(DeckId::a, t).ok());
    ASSERT_TRUE(until([&] { return studio.view(DeckId::a).state == DeckState::empty; }));
    ASSERT_EQ(log.size(), 1U);
    EXPECT_NE(log[0].find("Cannot load"), std::string::npos);
}

/// Checks StudioTest: manual start and empty queue.
TEST_F(StudioTest, ManualStartAndEmptyQueue) {
    ASSERT_TRUE(studio.cue(DeckId::a, item("one", 2000)).ok());
    EXPECT_FALSE(studio.play(DeckId::a).ok());  // Still loading.
    ASSERT_TRUE(until([&] { return studio.view(DeckId::a).state == DeckState::ready; }));
    ASSERT_TRUE(studio.play(DeckId::a).ok());
    EXPECT_EQ(studio.on_air(), DeckId::a);
    EXPECT_FALSE(studio.cue(DeckId::a, item("two", 100)).ok());  // On air.
    const auto next = studio.start_next();
    ASSERT_FALSE(next.ok());
    EXPECT_EQ(next.error().code, ErrorCode::not_found);
    studio.stop(DeckId::a);
    EXPECT_FALSE(studio.on_air().has_value());
    EXPECT_EQ(studio.view(DeckId::a).state, DeckState::ready);
}

/// Checks StudioTest: manual start next loads from queue.
TEST_F(StudioTest, ManualStartNextLoadsFromQueue) {
    ASSERT_TRUE(studio.cue(DeckId::a, item("one", 3000)).ok());
    ASSERT_TRUE(until([&] { return studio.view(DeckId::a).state == DeckState::ready; }));
    ASSERT_TRUE(studio.play(DeckId::a).ok());
    studio.queue().push_back(item("two", 3000));
    ASSERT_TRUE(studio.start_next().ok());
    ASSERT_TRUE(until([&] { return studio.on_air() == DeckId::b; }));
    EXPECT_TRUE(studio.queue().empty());
}

/// Checks StudioTest: auto dj picks from library.
TEST_F(StudioTest, AutoDjPicksFromLibrary) {
    studio.set_library({item("lib", 500)});
    studio.set_auto(true);
    ASSERT_TRUE(until([&] { return studio.on_air().has_value(); }));
    EXPECT_EQ(studio.view(*studio.on_air()).track->title, "lib");
    EXPECT_FALSE(studio.rotation().allowed(rotation_item(studio.library()[0]), now));
}

/// Checks StudioTest: auto dj plays a song when no category of the library has a weight.
TEST_F(StudioTest, AutoDjIgnoresWeightsThatMatchNothing) {
    studio.set_library({item("lib", 500)});
    studio.rotation().set_weights({{"Power", 4}});
    studio.set_auto(true);
    ASSERT_TRUE(until([&] { return studio.on_air().has_value(); }));
    EXPECT_EQ(studio.view(*studio.on_air()).track->title, "lib");
    ASSERT_EQ(studio.rotation().weights().size(), 1U);
}

/// Checks StudioTest: ms to next counts down.
TEST_F(StudioTest, MsToNextCountsDown) {
    studio.set_crossfade(CrossfadeSettings{CrossfadeMode::cut, 0, true});
    ASSERT_TRUE(studio.cue(DeckId::a, item("one", 5000)).ok());
    ASSERT_TRUE(until([&] { return studio.view(DeckId::a).state == DeckState::ready; }));
    ASSERT_TRUE(studio.play(DeckId::a).ok());
    const s64 first = studio.ms_to_next();
    EXPECT_GT(first, 4000);
    ASSERT_TRUE(until([&] { return studio.ms_to_next() < first; }));
}

}  // namespace
}  // namespace dc::air
