// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/rotation.hpp>

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace dc::air {

namespace {

/// Folds one ASCII byte to lower case.
constexpr char fold(char c) noexcept {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

/// Hashes text with ASCII case ignored (FNV-1a), so a lookup needs no folded copy.
struct FoldHash {
    using is_transparent = void;
    /// Gives the hash of the folded bytes.
    usize operator()(std::string_view text) const noexcept {
        u64 h = 0xcbf29ce484222325ULL;
        for (const char c : text) {
            h = (h ^ static_cast<unsigned char>(fold(c))) * 0x100000001b3ULL;
        }
        return static_cast<usize>(h);
    }
};

/// Compares text with ASCII case ignored.
struct FoldEqual {
    using is_transparent = void;
    /// Tells if the folded bytes are the same.
    bool operator()(std::string_view x, std::string_view y) const noexcept {
        if (x.size() != y.size()) {
            return false;
        }
        for (usize i = 0; i < x.size(); ++i) {
            if (fold(x[i]) != fold(y[i])) {
                return false;
            }
        }
        return true;
    }
};

/// A set of texts that the history owns, with case ignored.
using FoldSet = std::unordered_set<std::string_view, FoldHash, FoldEqual>;

}  // namespace

/// Changes A to Z into a to z. Other bytes stay.
std::string fold_case(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        c = fold(c);
    }
    return out;
}

/// Keeps the play, and removes plays that no rule can use any more.
void Rotation::record(const Track& track, s64 played_at_ms) {
    history_.push_back(
        PlayedItem{track.id, fold_case(track.artist), fold_case(track.title), fold_case(track.album), played_at_ms});
    const s64 keep = std::max({rules_.artist_ms, rules_.title_ms, rules_.album_ms, rules_.track_ms});
    while (!history_.empty() && played_at_ms - history_.front().played_at_ms > keep) {
        history_.pop_front();
    }
}

/// Compares the item with each play in the window of each rule.
bool Rotation::allowed(const Track& track, s64 now_ms) const {
    const std::string artist = fold_case(track.artist);
    const std::string title = fold_case(track.title);
    const std::string album = fold_case(track.album);
    for (const auto& p : history_) {
        const s64 age = now_ms - p.played_at_ms;
        if (rules_.track_ms > 0 && track.id != 0 && p.id == track.id && age < rules_.track_ms) {
            return false;
        }
        if (rules_.artist_ms > 0 && !artist.empty() && p.artist == artist && age < rules_.artist_ms) {
            return false;
        }
        if (rules_.title_ms > 0 && !title.empty() && p.title == title && age < rules_.title_ms) {
            return false;
        }
        if (rules_.album_ms > 0 && !album.empty() && p.album == album && age < rules_.album_ms) {
            return false;
        }
    }
    return true;
}

/// SplitMix64: fast, and good enough for a weighted choice.
u64 Rotation::next_random() noexcept {
    u64 z = (rng_ += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27U)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31U);
}

/// Finds the weight. A category that is not in the list has weight 1 when the list is empty, else 0.
u32 Rotation::weight_of(const std::string& category) const noexcept {
    if (weights_.empty()) {
        return 1;
    }
    for (const auto& w : weights_) {
        if (w.category == category) {
            return w.weight;
        }
    }
    return 0;
}

/// Builds sets of the blocked artists, titles and albums once, so the pass over the library is linear.
std::optional<RotationPick> Rotation::pick(std::span<const Track> library, s64 now_ms) {
    if (library.empty()) {
        return std::nullopt;
    }
    FoldSet artists;
    FoldSet titles;
    FoldSet albums;
    std::unordered_map<u64, s64> last_play;
    for (const auto& p : history_) {
        const s64 age = now_ms - p.played_at_ms;
        if (rules_.artist_ms > 0 && age < rules_.artist_ms && !p.artist.empty()) {
            artists.insert(p.artist);
        }
        if (rules_.title_ms > 0 && age < rules_.title_ms && !p.title.empty()) {
            titles.insert(p.title);
        }
        if (rules_.album_ms > 0 && age < rules_.album_ms && !p.album.empty()) {
            albums.insert(p.album);
        }
        if (p.id != 0) {
            last_play[p.id] = p.played_at_ms;
        }
    }
    const auto played_at = [&](const Track& t) {
        const auto it = t.id == 0 ? last_play.end() : last_play.find(t.id);
        return it == last_play.end() ? std::numeric_limits<s64>::min() : it->second;
    };

    // For each category: the allowed song that played least recently. Ties (for example songs that never
    // played) are broken at random with reservoir sampling, so a new library does not play in file order.
    struct Best {
        usize index;
        s64 played;
        u64 ties;
    };
    std::unordered_map<std::string, Best> best;
    usize fallback = 0;
    s64 fallback_played = std::numeric_limits<s64>::max();
    for (usize i = 0; i < library.size(); ++i) {
        const Track& t = library[i];
        const s64 played = played_at(t);
        if (played < fallback_played) {
            fallback = i;
            fallback_played = played;
        }
        if (weight_of(t.category) == 0) {
            continue;
        }
        if (played != std::numeric_limits<s64>::min() && rules_.track_ms > 0 && now_ms - played < rules_.track_ms) {
            continue;
        }
        if ((!t.artist.empty() && artists.count(std::string_view(t.artist)) != 0) ||
            (!t.title.empty() && titles.count(std::string_view(t.title)) != 0) ||
            (!t.album.empty() && albums.count(std::string_view(t.album)) != 0)) {
            continue;
        }
        auto [it, added] = best.try_emplace(t.category, Best{i, played, 1});
        if (added) {
            continue;
        }
        if (played < it->second.played) {
            it->second = Best{i, played, 1};
        } else if (played == it->second.played && next_random() % ++it->second.ties == 0) {
            it->second.index = i;
        }
    }
    if (best.empty()) {
        return RotationPick{fallback, true};
    }

    // A weighted choice of a category, in a fixed order so that the seed gives the same picks.
    std::vector<std::pair<std::string, Best>> choices(best.begin(), best.end());
    std::sort(choices.begin(), choices.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    u64 total = 0;
    for (const auto& c : choices) {
        total += weight_of(c.first);
    }
    u64 r = next_random() % total;
    for (const auto& c : choices) {
        const u64 w = weight_of(c.first);
        if (r < w) {
            return RotationPick{c.second.index, false};
        }
        r -= w;
    }
    return RotationPick{choices.back().second.index, false};
}

}  // namespace dc::air
