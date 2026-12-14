// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The gap killer: it finds the silence at the start and at the end of an item, so that the item starts
/// at its first sound and the next item starts at its last sound. It runs on the loader thread.

#include <deckcast/air/track.hpp>
#include <deckcast/audio/frame_reader.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>

namespace dc::air {

/// The settings of the gap killer.
struct GapSettings {
    bool enabled{true};        ///< Find the gaps.
    f32 threshold_db{-48.0F};  ///< A level below this value, in dBFS, is silence.
    s64 max_lead_ms{3000};     ///< The longest silence at the start that the gap killer removes.
    s64 max_tail_ms{10000};    ///< The longest silence at the end that the gap killer removes.
};

/// The silence at the two ends of an item.
struct Gaps {
    s64 lead_ms{0};  ///< The silence at the start.
    s64 tail_ms{0};  ///< The silence at the end.
};

/// Reads the start and the end of the audio and finds the silence. The reader then is at frame 0.
/// An audio of unknown length gives no tail.
[[nodiscard]] Result<Gaps> find_gaps(audio::FrameReader& reader, const GapSettings& settings);

/// Sets the cue in and the cue out of a track from its gaps. A marker that the track already has stays.
/// length_ms is the length of the file.
void apply_gaps(Track& track, const Gaps& gaps, s64 length_ms) noexcept;

}  // namespace dc::air
