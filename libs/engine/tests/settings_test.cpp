// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/settings.hpp>

#include <gtest/gtest.h>

namespace dc::air {
namespace {

/// Checks Settings: round trip.
TEST(Settings, RoundTrip) {
    Settings s;
    s.crossfade = CrossfadeSettings{CrossfadeMode::linear, 2500, false};
    s.weights = {{"Power", 4}, {"Gold", 1}};
    s.rules.artist_ms = 1234;
    s.duck_gain = 0.25F;
    s.gaps = GapSettings{false, -40.0F, 1000, 5000};
    s.keep = KeepSettings{{true, "https://keep", "keep_x"}, 3, "/tmp/cache"};
    s.backline = BacklineSettings{{true, "https://backline", "t"}, "fm"};
    s.talk.inputs = {{TalkKind::caller, "Line 1", "ab12", "USB phone box", 3, true, 0.5F, false}};
    s.talk.delay_ms = 10'000;
    s.talk.headphones = true;
    auto back = settings_from_json(to_json(s));
    ASSERT_TRUE(back.ok()) << back.error().message;
    const Settings& r = back.value();
    EXPECT_EQ(r.crossfade.mode, CrossfadeMode::linear);
    EXPECT_EQ(r.crossfade.duration_ms, 2500);
    EXPECT_FALSE(r.crossfade.use_outro_markers);
    ASSERT_EQ(r.weights.size(), 2U);
    EXPECT_EQ(r.weights[0].weight, 4U);
    EXPECT_EQ(r.rules.artist_ms, 1234);
    EXPECT_FLOAT_EQ(r.duck_gain, 0.25F);
    EXPECT_FALSE(r.gaps.enabled);
    EXPECT_FLOAT_EQ(r.gaps.threshold_db, -40.0F);
    EXPECT_EQ(r.gaps.max_tail_ms, 5000);
    EXPECT_EQ(r.talk, s.talk);
    EXPECT_TRUE(r.keep.enabled);
    EXPECT_EQ(r.keep.host, 3U);
    EXPECT_EQ(r.keep.cache_folder, std::filesystem::path("/tmp/cache"));
    EXPECT_EQ(r.backline.channel, "fm");
}

/// Checks Settings: defaults and errors.
TEST(Settings, DefaultsAndErrors) {
    auto d = settings_from_json("{}");
    ASSERT_TRUE(d.ok());
    EXPECT_EQ(d.value().crossfade.mode, CrossfadeMode::smooth);
    EXPECT_FALSE(d.value().keep.enabled);
    EXPECT_FALSE(d.value().keep.cache_folder.empty());
    EXPECT_EQ(settings_from_json(R"({"talk":{"delay_ms":-5}})").value().talk, TalkSettings{});
    EXPECT_FALSE(settings_from_json("[1]").ok());
    EXPECT_FALSE(settings_from_json(R"({"crossfade":{"duration_ms":"long"}})").ok());
}

/// Checks Settings: save and load.
TEST(Settings, SaveAndLoad) {
    const auto file = std::filesystem::temp_directory_path() / "air-tests" / "settings" / "settings.json";
    std::filesystem::remove_all(file.parent_path());
    EXPECT_TRUE(load_settings(file).ok());  // Missing file: defaults.
    Settings s;
    s.duck_gain = 0.75F;
    ASSERT_TRUE(save_settings(s, file).ok());
    EXPECT_FLOAT_EQ(load_settings(file).value().duck_gain, 0.75F);
}

}  // namespace
}  // namespace dc::air
