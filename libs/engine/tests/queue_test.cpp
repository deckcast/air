// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/queue.hpp>

#include <gtest/gtest.h>

namespace dc::air {
namespace {

/// Makes a track with a title and a length.
Track item(const char* title, s64 ms) {
    Track t;
    t.title = title;
    t.duration_ms = ms;
    return t;
}

/// Checks Queue: update_track changes the items of the same track and keeps their request data.
TEST(Queue, UpdateTrackKeepsRequests) {
    Queue q;
    Track a = item("a", 1000);
    a.id = 5;
    Track asked = a;
    asked.request = true;
    asked.requested_by = "Sam";
    q.push_back(a);
    q.push_back(item("b", 1000));
    q.push_back(asked);
    Track changed = a;
    changed.title = "A2";
    changed.cue_in_ms = 200;
    EXPECT_EQ(q.update_track(changed), 2U);
    EXPECT_EQ(q.items()[0].track.title, "A2");
    EXPECT_EQ(q.items()[1].track.title, "b");
    EXPECT_EQ(q.items()[2].track.cue_in_ms, 200);
    EXPECT_TRUE(q.items()[2].track.request);
    EXPECT_EQ(q.items()[2].track.requested_by, "Sam");
}

/// Checks Queue: push pop keeps order.
TEST(Queue, PushPopKeepsOrder) {
    Queue q;
    q.push_back(item("b", 1000));
    q.push_front(item("a", 1000));
    q.push_back(item("c", 1000));
    ASSERT_EQ(q.size(), 3U);
    EXPECT_EQ(q.pop_front()->title, "a");
    EXPECT_EQ(q.pop_front()->title, "b");
    EXPECT_EQ(q.pop_front()->title, "c");
    EXPECT_FALSE(q.pop_front().has_value());
}

/// Checks Queue: move and remove use keys.
TEST(Queue, MoveAndRemoveUseKeys) {
    Queue q;
    const u64 a = q.push_back(item("a", 1000));
    q.push_back(item("b", 1000));
    const u64 c = q.push_back(item("c", 1000));
    EXPECT_TRUE(q.move(c, 0));
    EXPECT_EQ(q.items()[0].track.title, "c");
    EXPECT_TRUE(q.remove(a));
    EXPECT_FALSE(q.remove(a));
    EXPECT_FALSE(q.move(999, 0));
    ASSERT_EQ(q.size(), 2U);
    EXPECT_EQ(q.items()[1].track.title, "b");
}

/// Checks Queue: start times follow transition points.
TEST(Queue, StartTimesFollowTransitionPoints) {
    Queue q;
    q.push_back(item("a", 60000));
    q.push_back(item("b", 30000));
    q.push_back(item("c", 30000));
    CrossfadeSettings s;
    s.duration_ms = 5000;
    const auto times = q.start_times_ms(10000, s);
    ASSERT_EQ(times.size(), 3U);
    EXPECT_EQ(times[0], 10000);
    EXPECT_EQ(times[1], 65000);
    EXPECT_EQ(times[2], 90000);
    EXPECT_EQ(q.total_ms(s), 55000 + 25000 + 30000);
}

}  // namespace
}  // namespace dc::air
