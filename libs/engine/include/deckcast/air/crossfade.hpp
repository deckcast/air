// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The transition from one item to the next: the mode, the length and the start point.

#include <deckcast/air/track.hpp>
#include <deckcast/base/types.hpp>

#include <string_view>
#include <utility>

namespace dc::air {

/// How the next item replaces the item on air.
enum class CrossfadeMode {
    cut,     ///< The next item starts when the item on air stops. There is no overlap.
    linear,  ///< The gains move in straight lines during the overlap.
    smooth,  ///< Equal-power gains. The total level stays constant during the overlap.
};

/// The settings of the transitions.
struct CrossfadeSettings {
    CrossfadeMode mode{CrossfadeMode::smooth};  ///< The mode.
    s64 duration_ms{4000};                      ///< The length of the overlap. The cut mode ignores it.
    bool use_outro_markers{true};               ///< Start at the outro marker of the item, when it has one.
};

/// Gives the gains (outgoing, incoming) at position t of a transition, from 0 to 1. Real-time safe.
[[nodiscard]] std::pair<f32, f32> transition_gains(CrossfadeMode mode, f32 t) noexcept;

/// Gives the time in the outgoing item, in ms from the start of its file, where the next item starts.
[[nodiscard]] s64 transition_start_ms(const Track& outgoing, const CrossfadeSettings& settings) noexcept;

/// Gives the length of the overlap, in ms, for a transition that starts at transition_start_ms().
[[nodiscard]] s64 transition_length_ms(const Track& outgoing, const CrossfadeSettings& settings) noexcept;

/// Gives the English name of a mode, for example "Smooth".
[[nodiscard]] std::string_view to_string(CrossfadeMode mode) noexcept;

}  // namespace dc::air
