// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The catalog: Air's view of the shared DeckCast music library (dc_library). It gives the tracks as
/// air::Track values, with their cue markers, writes the changes of the song information editor and
/// logs each play.
///
/// Air keeps its markers as library cues:
///   cue in  = the "load" cue,
///   intro   = a memory cue with the name "Intro",
///   outro   = the "fade_out" cue,
///   cue out = a memory cue with the name "Cue out".
/// The category is the grouping tag. When the grouping is empty, the category is the genre.
///
/// A Catalog is for one thread at a time. It is not for the audio thread.

#include <deckcast/air/track.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>
#include <deckcast/library/library.hpp>

#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dc::air {

/// The name of the memory cue that holds the end of the intro.
inline constexpr std::string_view intro_cue_name = "Intro";

/// The name of the memory cue that holds the cue out.
inline constexpr std::string_view cue_out_cue_name = "Cue out";

/// The origin of Air's changes in the change log of the database, and the source of its plays.
inline constexpr std::string_view catalog_origin = "air";

/// Makes an Air track from a library track and its cues.
[[nodiscard]] Track track_from_library(const library::Track& source, std::span<const library::Cue> cues);

/// Writes the tags of an Air track into a library track. The other fields of the library track stay.
void tags_to_library(const Track& source, library::Track& target);

/// Writes the markers of an Air track into a list of library cues. The cues that are not Air markers
/// stay. A marker with the value 0 has no cue.
void markers_to_cues(const Track& source, std::vector<library::Cue>& cues);

/// Air's view of the shared music library.
class Catalog {
public:
    /// Finds the profile of the shared database (see deckcast/db/profile.hpp) and opens the library.
    [[nodiscard]] static Result<std::unique_ptr<Catalog>> open_shared();

    /// Opens a private library in memory, for the tests and the demonstration mode.
    [[nodiscard]] static Result<std::unique_ptr<Catalog>> open_memory();

    /// Opens the library on a connection that is already open. name is the name of the database for people.
    [[nodiscard]] static Result<std::unique_ptr<Catalog>> open(std::unique_ptr<db::Connection> connection,
                                                               std::string name);

    /// Gives the name of the database for people, for example a profile name or a file name.
    [[nodiscard]] const std::string& name() const noexcept { return name_; }

    /// Gives all the tracks of the library.
    [[nodiscard]] Result<std::vector<Track>> tracks();

    /// Gives one track, or no value when the library does not have it.
    [[nodiscard]] Result<std::optional<Track>> find(u64 id);

    /// Adds a file to the library, or reads its tags again when it changed. Gives the track.
    [[nodiscard]] Result<Track> add_file(const std::filesystem::path& file);

    /// Writes the tags and the markers of a track that the library has.
    [[nodiscard]] Result<void> save(const Track& track);

    /// Records that a track played, at a time in milliseconds since 1970.
    [[nodiscard]] Result<void> record_play(u64 id, s64 played_at_ms);

    /// Gives the IDs of the tracks that agree with a search text.
    [[nodiscard]] Result<std::vector<u64>> search(std::string_view text);

    /// Gives the library, for operations that the catalog does not have.
    [[nodiscard]] library::Library& library() noexcept { return *library_; }

private:
    /// Keeps the library and its name.
    Catalog(std::unique_ptr<library::Library> library, std::string name);

    /// Reads one track and its cues.
    [[nodiscard]] Result<std::optional<Track>> read(library::TrackId id);

    std::unique_ptr<library::Library> library_;
    std::string name_;
};

}  // namespace dc::air
