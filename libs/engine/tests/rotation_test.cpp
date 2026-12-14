// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/rotation.hpp>

#include <gtest/gtest.h>

#include <map>
#include <vector>

namespace dc::air {
namespace {

/// Makes a library item.
Track song(u64 id, const char* artist, const char* title, const char* category) {
    Track t;
    t.id = id;
    t.artist = artist;
    t.title = title;
    t.category = category;
    t.duration_ms = 200000;
    return t;
}

constexpr s64 kMinute = 60000;

/// Checks Rotation: empty library gives nothing.
TEST(Rotation, EmptyLibraryGivesNothing) {
    Rotation r;
    EXPECT_FALSE(r.pick({}, 0).has_value());
}

/// Checks Rotation: artist separation ignores case.
TEST(Rotation, ArtistSeparationIgnoresCase) {
    Rotation r;
    r.record(song(1, "The Band", "One", "A"), 0);
    EXPECT_FALSE(r.allowed(song(2, "the band", "Two", "A"), 10 * kMinute));
    EXPECT_TRUE(r.allowed(song(2, "the band", "Two", "A"), 46 * kMinute));
    EXPECT_TRUE(r.allowed(song(3, "Other", "Three", "A"), kMinute));
}

/// Checks Rotation: pick obeys rules.
TEST(Rotation, PickObeysRules) {
    Rotation r;
    const std::vector<Track> lib{song(1, "X", "a", "A"), song(2, "X", "b", "A"), song(3, "Y", "c", "A")};
    r.record(lib[0], 0);
    for (int i = 0; i < 20; ++i) {
        const auto p = r.pick(lib, kMinute);
        ASSERT_TRUE(p.has_value());
        EXPECT_EQ(p->index, 2U);
        EXPECT_FALSE(p->relaxed);
    }
}

/// Checks Rotation: relaxes when nothing is allowed.
TEST(Rotation, RelaxesWhenNothingIsAllowed) {
    Rotation r;
    const std::vector<Track> lib{song(1, "X", "a", "A"), song(2, "X", "b", "A")};
    r.record(lib[1], 0);
    r.record(lib[0], kMinute);
    const auto p = r.pick(lib, 2 * kMinute);
    ASSERT_TRUE(p.has_value());
    EXPECT_TRUE(p->relaxed);
    EXPECT_EQ(p->index, 1U);  // It played least recently.
}

/// Checks Rotation: weights set the share.
TEST(Rotation, WeightsSetTheShare) {
    Rotation r(42);
    r.set_rules(SeparationRules{0, 0, 0, 0});
    r.set_weights({{"Power", 3}, {"Gold", 1}, {"Off", 0}});
    const std::vector<Track> lib{song(1, "A", "a", "Power"), song(2, "B", "b", "Gold"), song(3, "C", "c", "Off")};
    std::map<usize, int> counts;
    for (int i = 0; i < 4000; ++i) {
        counts[r.pick(lib, i)->index]++;
    }
    EXPECT_EQ(counts[2], 0);
    EXPECT_NEAR(counts[0] / 4000.0, 0.75, 0.04);
    EXPECT_NEAR(counts[1] / 4000.0, 0.25, 0.04);
}

/// Checks Rotation: least recently played first.
TEST(Rotation, LeastRecentlyPlayedFirst) {
    Rotation r;
    r.set_rules(SeparationRules{0, 0, 0, 0});
    const std::vector<Track> lib{song(1, "A", "a", "P"), song(2, "B", "b", "P"), song(3, "C", "c", "P")};
    r.record(lib[0], 0);
    r.record(lib[2], 1);
    r.record(lib[1], 2);
    EXPECT_EQ(r.pick(lib, 3)->index, 0U);
}

/// Checks Rotation: history drops old plays.
TEST(Rotation, HistoryDropsOldPlays) {
    Rotation r;
    r.set_rules(SeparationRules{kMinute, kMinute, 0, kMinute});
    r.record(song(1, "A", "a", "P"), 0);
    r.record(song(2, "B", "b", "P"), 10 * kMinute);
    ASSERT_EQ(r.history().size(), 1U);
    EXPECT_EQ(r.history().front().id, 2U);
}

}  // namespace
}  // namespace dc::air
