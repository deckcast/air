// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/queue.hpp>

#include <algorithm>
#include <iterator>
#include <utility>

namespace dc::air {

/// Adds the item at the end.
u64 Queue::push_back(Track track) {
    return insert(items_.size(), std::move(track));
}

/// Adds the item at the start.
u64 Queue::push_front(Track track) {
    return insert(0, std::move(track));
}

/// Adds the item with a new key.
u64 Queue::insert(usize index, Track track) {
    const u64 key = next_key_++;
    const usize at = std::min(index, items_.size());
    items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(at), QueueItem{key, std::move(track)});
    return key;
}

/// Finds the key and erases the item.
bool Queue::remove(u64 key) {
    const auto it = std::find_if(items_.begin(), items_.end(), [key](const QueueItem& i) { return i.key == key; });
    if (it == items_.end()) {
        return false;
    }
    items_.erase(it);
    return true;
}

/// Finds the items of the track and replaces their tracks, with the request data of each item.
usize Queue::update_track(const Track& changed) {
    usize count = 0;
    for (auto& item : items_) {
        Track& t = item.track;
        const bool same = changed.id != 0 ? t.id == changed.id : (!changed.file.empty() && t.file == changed.file);
        if (!same) {
            continue;
        }
        const bool request = t.request;
        std::string requested_by = std::move(t.requested_by);
        t = changed;
        t.request = request;
        t.requested_by = std::move(requested_by);
        ++count;
    }
    return count;
}

/// Takes the item out and puts it back at the position.
bool Queue::move(u64 key, usize index) {
    const auto it = std::find_if(items_.begin(), items_.end(), [key](const QueueItem& i) { return i.key == key; });
    if (it == items_.end()) {
        return false;
    }
    QueueItem item = std::move(*it);
    items_.erase(it);
    const usize at = std::min(index, items_.size());
    items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(at), std::move(item));
    return true;
}

/// Takes the first item.
std::optional<Track> Queue::pop_front() {
    if (items_.empty()) {
        return std::nullopt;
    }
    Track track = std::move(items_.front().track);
    items_.erase(items_.begin());
    return track;
}

/// Adds the time from the cue in to the transition point of each item.
std::vector<s64> Queue::start_times_ms(s64 first_start_ms, const CrossfadeSettings& settings) const {
    std::vector<s64> times;
    times.reserve(items_.size());
    s64 t = first_start_ms;
    for (const auto& item : items_) {
        times.push_back(t);
        t += transition_start_ms(item.track, settings) - item.track.cue_in_ms;
    }
    return times;
}

/// Adds the play time of each item, less the overlap with the next item.
s64 Queue::total_ms(const CrossfadeSettings& settings) const {
    s64 total = 0;
    for (usize i = 0; i < items_.size(); ++i) {
        const Track& t = items_[i].track;
        total += i + 1 < items_.size() ? transition_start_ms(t, settings) - t.cue_in_ms : t.play_ms();
    }
    return total;
}

}  // namespace dc::air
