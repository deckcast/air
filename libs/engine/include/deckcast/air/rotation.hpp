// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// Auto DJ rotation: it picks the next song from the library with category weights and separation rules.

#include <deckcast/air/track.hpp>
#include <deckcast/base/types.hpp>

#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dc::air {

/// The weight of one category. A category with weight 4 plays about four times as often as one with 1.
struct CategoryWeight {
    std::string category;  ///< The category name, as in Track::category.
    u32 weight{1};         ///< The relative weight. 0 never plays the category.
};

/// The minimum times between two plays. 0 turns a rule off.
struct SeparationRules {
    s64 artist_ms{45LL * 60 * 1000};     ///< The same artist.
    s64 title_ms{3LL * 60 * 60 * 1000};  ///< The same title.
    s64 album_ms{0};                     ///< The same album.
    s64 track_ms{6LL * 60 * 60 * 1000};  ///< The same library item.
};

/// One play in the history of the rotation.
struct PlayedItem {
    u64 id{0};            ///< The library ID.
    std::string artist;   ///< The artist, in lower case.
    std::string title;    ///< The title, in lower case.
    std::string album;    ///< The album, in lower case.
    s64 played_at_ms{0};  ///< The time of the play.
};

/// The result of Rotation::pick().
struct RotationPick {
    usize index{0};       ///< The index of the item in the library.
    bool relaxed{false};  ///< No item obeyed all rules, so the rotation ignored the separation rules.
};

/// Picks songs for Auto DJ. Call it from one control thread.
class Rotation {
public:
    /// Makes a rotation. The seed makes the random choices repeatable, for the tests.
    explicit Rotation(u64 seed = 0x5eed'a1a1'0000'0001ULL) noexcept : rng_(seed) {}

    /// Sets the category weights. With no weights, all categories have weight 1.
    void set_weights(std::vector<CategoryWeight> weights) { weights_ = std::move(weights); }

    /// Gives the category weights.
    [[nodiscard]] const std::vector<CategoryWeight>& weights() const noexcept { return weights_; }

    /// Sets the separation rules.
    void set_rules(const SeparationRules& rules) noexcept { rules_ = rules; }

    /// Gives the separation rules.
    [[nodiscard]] const SeparationRules& rules() const noexcept { return rules_; }

    /// Adds a play to the history. Removes plays that are older than the longest rule.
    void record(const Track& track, s64 played_at_ms);

    /// Gives the history, oldest first.
    [[nodiscard]] const std::deque<PlayedItem>& history() const noexcept { return history_; }

    /// Tells if an item obeys all separation rules at a time.
    [[nodiscard]] bool allowed(const Track& track, s64 now_ms) const;

    /// Picks the next item: a weighted random category that has an allowed song, then the allowed song in
    /// it that played least recently. When no song is allowed, it picks the song that played least
    /// recently, so that the station does not go silent. Gives no value for an empty library.
    [[nodiscard]] std::optional<RotationPick> pick(std::span<const Track> library, s64 now_ms);

private:
    /// Gives the next random number (SplitMix64).
    u64 next_random() noexcept;

    /// Gives the weight of a category.
    [[nodiscard]] u32 weight_of(const std::string& category) const noexcept;

    std::vector<CategoryWeight> weights_;
    SeparationRules rules_;
    std::deque<PlayedItem> history_;
    u64 rng_;
};

/// Gives a copy of text with ASCII letters in lower case. The rules compare text in this form.
[[nodiscard]] std::string fold_case(std::string_view text);

}  // namespace dc::air
