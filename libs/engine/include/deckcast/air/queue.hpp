// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The play queue: the items that play next, in order, with their start times.

#include <deckcast/air/crossfade.hpp>
#include <deckcast/air/track.hpp>
#include <deckcast/base/types.hpp>

#include <optional>
#include <vector>

namespace dc::air {

/// One item in the queue. The key stays the same when the item moves.
struct QueueItem {
    u64 key{0};   ///< A unique key in this queue.
    Track track;  ///< The item.
};

/// The items that play next. Call it from one control thread.
class Queue {
public:
    /// Adds an item at the end. Gives its key.
    u64 push_back(Track track);

    /// Adds an item at the start, so that it plays next. Gives its key.
    u64 push_front(Track track);

    /// Adds an item at a position. A position after the end adds it at the end. Gives its key.
    u64 insert(usize index, Track track);

    /// Removes an item. Gives false when the queue does not have the key.
    bool remove(u64 key);

    /// Moves an item to a position. Gives false when the queue does not have the key.
    bool move(u64 key, usize index);

    /// Copies the tags and the markers of a changed track into the items of the same track: the same library ID,
    /// or the same file when the ID is 0. The request data of each item stays. Gives the number of changed items.
    usize update_track(const Track& changed);

    /// Removes the first item and gives it. Gives no value when the queue is empty.
    std::optional<Track> pop_front();

    /// Removes all items.
    void clear() noexcept { items_.clear(); }

    /// Gives the items in play order.
    [[nodiscard]] const std::vector<QueueItem>& items() const noexcept { return items_; }

    /// Gives the number of items.
    [[nodiscard]] usize size() const noexcept { return items_.size(); }

    /// Tells if the queue has no items.
    [[nodiscard]] bool empty() const noexcept { return items_.empty(); }

    /// Gives the start time of each item, in ms after now. first_start_ms is the time until the first
    /// item starts. Each next item starts at the transition point of the item before it.
    [[nodiscard]] std::vector<s64> start_times_ms(s64 first_start_ms, const CrossfadeSettings& settings) const;

    /// Gives the total time of all items, with the overlaps of the transitions removed.
    [[nodiscard]] s64 total_ms(const CrossfadeSettings& settings) const;

private:
    std::vector<QueueItem> items_;
    u64 next_key_{1};
};

}  // namespace dc::air
