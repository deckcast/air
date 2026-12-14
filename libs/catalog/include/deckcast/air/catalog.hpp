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
/// Air keeps its playout statistics in its own table (air_play, module "air"). It does not change the play
/// count, the last play or the play history of the shared library, so that the statistics of each
/// program stay separate.
///
/// A Catalog is for one thread at a time. It is not for the audio thread.

#include <deckcast/air/track.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>
#include <deckcast/db/migrate.hpp>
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

/// The origin of Air's changes in the change log of the database.
inline constexpr std::string_view catalog_origin = "air";

/// The schema module of Air's own tables in the shared database.
inline constexpr std::string_view catalog_module = "air";

/// The schema version of Air's own tables that this code writes.
inline constexpr int catalog_schema_version = 1;

/// Gives the migration steps of Air's own tables for a back end.
[[nodiscard]] std::span<const db::Migration> catalog_schema(db::Backend backend) noexcept;

/// One play in Air's play log.
struct AirPlay {
    u64 track_id{0};                  ///< The library ID, or 0 for an item that is not in the library.
    s64 played_at_ms{0};              ///< When the item went on air, in milliseconds since 1970.
    std::string title;                ///< The title at the time of the play.
    std::string artist;               ///< The artist at the time of the play.
    std::string album;                ///< The album at the time of the play.
    std::string category;             ///< The category at the time of the play.
    TrackKind kind{TrackKind::song};  ///< The kind of the item.
    bool request{false};              ///< A listener asked for the item.
    std::string requested_by;         ///< The name of the listener, for a request.
};

/// Air's statistics of one track.
struct PlayStats {
    s64 play_count{0};                  ///< How many times Air played the track.
    std::optional<s64> last_played_ms;  ///< The last play by Air, or no value.
};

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

    /// Adds a play to Air's play log, at a time in milliseconds since 1970. An item that is not in the
    /// library (ID 0) goes into the log too. The statistics of the shared library do not change.
    [[nodiscard]] Result<void> record_play(const Track& track, s64 played_at_ms);

    /// Gives the plays of Air at or after a time, oldest first, at most limit plays (the newest ones).
    [[nodiscard]] Result<std::vector<AirPlay>> plays_since(s64 since_ms, int limit = 10000);

    /// Gives Air's statistics of one track.
    [[nodiscard]] Result<PlayStats> play_stats(u64 id);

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
