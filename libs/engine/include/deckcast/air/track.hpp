// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The data of one item that Air can play: a song, a jingle, an advert or a cart.

#include <deckcast/base/types.hpp>
#include <deckcast/broadcast/rotation.hpp>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <string>

namespace dc::air {

/// The kind of an item. The rotation rules and the logs use it.
enum class TrackKind {
    song,         ///< A music track.
    jingle,       ///< A station ID or a jingle.
    promo,        ///< A promotion of a show or an event.
    advert,       ///< An advertisement.
    sweeper,      ///< A short sound over a transition.
    voice_track,  ///< A recorded link of a presenter.
};

/// One item that Air can play. All times are in milliseconds from the start of the file.
struct Track {
    u64 id{0};                        ///< The library ID. 0 for a file that is not in the library.
    std::string title;                ///< The title.
    std::string artist;               ///< The artist.
    std::string album;                ///< The album.
    std::string category;             ///< The rotation category, for example "Power" or "Recurrent".
    TrackKind kind{TrackKind::song};  ///< The kind of the item.
    std::filesystem::path file;       ///< The local file. Empty when only the media server knows the file.
    std::optional<u64> keep_file;     ///< The file ID on the media server (DeckCast Keep), when it is known.
    s64 duration_ms{0};               ///< The length of the file.
    s64 cue_in_ms{0};                 ///< Play starts at this time.
    s64 intro_ms{0};                  ///< The end of the intro, for talk over. 0 means no intro.
    s64 outro_ms{0};                  ///< The start of the outro. The next item can start here. 0 means not set.
    s64 cue_out_ms{0};                ///< Play stops at this time. 0 means the end of the file.
    bool request{false};              ///< A listener asked for this item.
    std::string requested_by;         ///< The name of the listener, for a request.

    /// Gives the time where play stops: cue_out_ms, or duration_ms when cue out is not set.
    [[nodiscard]] s64 end_ms() const noexcept { return cue_out_ms > 0 ? cue_out_ms : duration_ms; }

    /// Gives the length of play from cue in to the end. The value is never negative.
    [[nodiscard]] s64 play_ms() const noexcept { return std::max<s64>(0, end_ms() - cue_in_ms); }
};

/// Gives the parts of an item that the rotation uses. The texts point into the track.
[[nodiscard]] inline broadcast::RotationItem rotation_item(const Track& track) noexcept {
    return {static_cast<broadcast::MediaId>(track.id), track.artist, track.title, track.album, track.category};
}

}  // namespace dc::air
