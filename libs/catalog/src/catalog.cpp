// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/catalog.hpp>
#include <deckcast/base/path.hpp>
#include <deckcast/db/profile.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <unordered_map>
#include <utility>

namespace dc::air {
namespace {

/// Compares two texts, with no difference between upper case and lower case (ASCII only).
bool same_text(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

/// Gives the kind of an item from its genre. A genre that is not a kind gives a song.
TrackKind kind_from_genre(std::string_view genre) noexcept {
    static constexpr std::array<std::pair<std::string_view, TrackKind>, 7> kinds{{
        {"Jingle", TrackKind::jingle},
        {"Station ID", TrackKind::jingle},
        {"Promo", TrackKind::promo},
        {"Advert", TrackKind::advert},
        {"Commercial", TrackKind::advert},
        {"Sweeper", TrackKind::sweeper},
        {"Voice track", TrackKind::voice_track},
    }};
    for (const auto& [name, kind] : kinds) {
        if (same_text(genre, name)) {
            return kind;
        }
    }
    return TrackKind::song;
}

/// Tells whether a cue holds one of Air's markers.
bool is_air_marker(const library::Cue& cue) noexcept {
    switch (cue.kind) {
        case library::CueKind::load:
        case library::CueKind::fade_out: return true;
        case library::CueKind::memory: return cue.name == intro_cue_name || cue.name == cue_out_cue_name;
        default: return false;
    }
}

/// Rounds a cue position to whole milliseconds. A negative position gives 0.
s64 to_ms(f64 position) noexcept {
    return position > 0.0 ? static_cast<s64>(std::llround(position)) : 0;
}

/// Makes a cue of a kind at a time, with a name.
library::Cue make_cue(library::CueKind kind, s64 ms, std::string_view name = {}) {
    library::Cue cue;
    cue.kind = kind;
    cue.start_ms = static_cast<f64>(ms);
    cue.name = std::string(name);
    return cue;
}

/// Gives the name of a database for people: the profile name, the SQLite file name or the back end.
std::string database_name(const db::Profile& profile) {
    if (!profile.name.empty()) {
        return profile.name;
    }
    const auto& c = profile.config;
    if (c.backend == db::Backend::sqlite) {
        return c.file.empty() ? std::string("memory") : path_to_utf8(c.file.filename());
    }
    return std::string(db::to_string(c.backend)) + (c.host.empty() ? "" : " on " + c.host);
}

}  // namespace

/// Copies the tags and reads the four Air markers from the cues. Other cues have no effect.
Track track_from_library(const library::Track& source, std::span<const library::Cue> cues) {
    Track t;
    t.id = static_cast<u64>(source.id);
    t.title = source.title;
    t.artist = source.artist;
    t.album = source.album;
    t.category = source.grouping.empty() ? source.genre : source.grouping;
    t.kind = kind_from_genre(source.genre);
    t.file = source.path;
    t.duration_ms = source.length_ms;
    for (const auto& cue : cues) {
        switch (cue.kind) {
            case library::CueKind::load: t.cue_in_ms = to_ms(cue.start_ms); break;
            case library::CueKind::fade_out: t.outro_ms = to_ms(cue.start_ms); break;
            case library::CueKind::memory:
                if (cue.name == intro_cue_name) {
                    t.intro_ms = to_ms(cue.start_ms);
                } else if (cue.name == cue_out_cue_name) {
                    t.cue_out_ms = to_ms(cue.start_ms);
                }
                break;
            default: break;
        }
    }
    return t;
}

/// Copies the title, the artist, the album and the category.
void tags_to_library(const Track& source, library::Track& target) {
    target.title = source.title;
    target.artist = source.artist;
    target.album = source.album;
    // The category goes into the grouping. A category that only repeats the genre stays in the genre.
    if (!(target.grouping.empty() && source.category == target.genre)) {
        target.grouping = source.category;
    }
}

/// Removes the old Air markers and adds one cue for each marker that is set.
void markers_to_cues(const Track& source, std::vector<library::Cue>& cues) {
    std::erase_if(cues, is_air_marker);
    if (source.cue_in_ms > 0) {
        cues.push_back(make_cue(library::CueKind::load, source.cue_in_ms));
    }
    if (source.intro_ms > 0) {
        cues.push_back(make_cue(library::CueKind::memory, source.intro_ms, intro_cue_name));
    }
    if (source.outro_ms > 0) {
        cues.push_back(make_cue(library::CueKind::fade_out, source.outro_ms));
    }
    if (source.cue_out_ms > 0) {
        cues.push_back(make_cue(library::CueKind::memory, source.cue_out_ms, cue_out_cue_name));
    }
}

/// Keeps the library and its name.
Catalog::Catalog(std::unique_ptr<library::Library> library, std::string name)
    : library_(std::move(library)), name_(std::move(name)) {}

/// Finds the profile, opens its connection and opens the library on it.
Result<std::unique_ptr<Catalog>> Catalog::open_shared() {
    auto profile = db::find_profile();
    if (!profile.ok()) {
        return profile.error();
    }
    auto connection = db::open_profile(profile.value());
    if (!connection.ok()) {
        return connection.error();
    }
    return open(std::move(connection).value(), database_name(profile.value()));
}

/// Opens a SQLite library in memory.
Result<std::unique_ptr<Catalog>> Catalog::open_memory() {
    auto connection = db::Connection::open(db::Config{});
    if (!connection.ok()) {
        return connection.error();
    }
    return open(std::move(connection).value(), "memory");
}

/// Opens the library on the connection.
Result<std::unique_ptr<Catalog>> Catalog::open(std::unique_ptr<db::Connection> connection, std::string name) {
    if (!connection) {
        return Error{ErrorCode::invalid_argument, "No database connection"};
    }
    const db::Backend backend = connection->backend();
    auto library = library::Library::open(std::move(connection), catalog_origin);
    if (!library.ok()) {
        return library.error();
    }
    if (auto v = db::migrate(library.value()->connection(), catalog_module, catalog_schema(backend)); !v.ok()) {
        return v.error();
    }
    return std::unique_ptr<Catalog>(new Catalog(std::move(library).value(), std::move(name)));
}

/// Reads the track and its cues, and makes an Air track.
Result<std::optional<Track>> Catalog::read(library::TrackId id) {
    auto found = library_->find_track(id);
    if (!found.ok()) {
        return found.error();
    }
    if (!found.value()) {
        return std::optional<Track>{};
    }
    auto cues = library_->cues(id);
    if (!cues.ok()) {
        return cues.error();
    }
    return std::optional<Track>{track_from_library(*found.value(), cues.value())};
}

/// Reads each track of the library in the order of the IDs.
Result<std::vector<Track>> Catalog::tracks() {
    auto ids = library_->track_ids();
    if (!ids.ok()) {
        return ids.error();
    }
    std::vector<Track> out;
    out.reserve(ids.value().size());
    for (const auto id : ids.value()) {
        auto track = read(id);
        if (!track.ok()) {
            return track.error();
        }
        if (track.value()) {
            out.push_back(std::move(*track.value()));
        }
    }
    return out;
}

/// Reads one track.
Result<std::optional<Track>> Catalog::find(u64 id) {
    return read(static_cast<library::TrackId>(id));
}

/// Scans the file into the library and reads the track back.
Result<Track> Catalog::add_file(const std::filesystem::path& file) {
    auto scanned = library_->scan_file(file);
    if (!scanned.ok()) {
        return scanned.error();
    }
    auto track = read(scanned.value().id);
    if (!track.ok()) {
        return track.error();
    }
    if (!track.value()) {
        return Error{ErrorCode::not_found, "The library did not keep the file"};
    }
    return std::move(*track.value());
}

/// Writes the tags and the cues of the track in one transaction.
Result<void> Catalog::save(const Track& track) {
    const auto id = static_cast<library::TrackId>(track.id);
    auto found = library_->find_track(id);
    if (!found.ok()) {
        return found.error();
    }
    if (!found.value()) {
        return Error{ErrorCode::not_found, "The track is not in the library"};
    }
    auto cues = library_->cues(id);
    if (!cues.ok()) {
        return cues.error();
    }
    auto stored = std::move(*found.value());
    tags_to_library(track, stored);
    markers_to_cues(track, cues.value());
    auto transaction = db::Transaction::begin(library_->connection());
    if (!transaction.ok()) {
        return transaction.error();
    }
    if (auto updated = library_->update_track(stored); !updated.ok()) {
        return updated;
    }
    if (auto set = library_->set_cues(id, cues.value()); !set.ok()) {
        return set;
    }
    return transaction.value().commit();
}

/// Records the play in the play log of the library with the program "air", then adds its radio data, in
/// one transaction.
Result<library::PlayId> Catalog::record_play(const Track& track, s64 played_at_ms) {
    auto transaction = db::Transaction::begin(library_->connection());
    if (!transaction.ok()) {
        return transaction.error();
    }
    library::PlayRecord record;
    record.app = std::string(library::apps::air);
    if (track.id != 0) {
        record.track = static_cast<library::TrackId>(track.id);
    }
    record.played_at_ms = played_at_ms;
    record.title = track.title;
    record.artist = track.artist;
    record.album = track.album;
    auto play = library_->record_play(record);
    if (!play.ok()) {
        return play.error();
    }
    auto inserted = library_->connection().run(
        "INSERT INTO air_play (play_id, category, kind, request, requested_by) VALUES (?, ?, ?, ?, ?)",
        {play.value(), track.category, static_cast<s64>(track.kind), s64{track.request ? 1 : 0}, track.requested_by});
    if (!inserted.ok()) {
        return inserted.error();
    }
    if (auto committed = transaction.value().commit(); !committed.ok()) {
        return committed.error();
    }
    return play.value();
}

/// Reads the plays from the play log of the library, then their radio data from air_play.
Result<std::vector<AirPlay>> Catalog::plays_since(s64 since_ms, int limit) {
    auto entries = library_->history(library::HistoryQuery{std::string(library::apps::air), since_ms, {}, limit});
    if (!entries.ok()) {
        return entries.error();
    }
    std::vector<AirPlay> out;
    out.reserve(entries.value().size());
    // history() gives the newest first. Air gives the oldest first.
    for (auto it = entries.value().rbegin(); it != entries.value().rend(); ++it) {
        AirPlay p;
        p.play_id = it->id;
        p.track_id = it->track ? static_cast<u64>(*it->track) : 0;
        p.played_at_ms = it->played_at_ms;
        p.title = it->title;
        p.artist = it->artist;
        p.album = it->album;
        out.push_back(std::move(p));
    }
    if (out.empty()) {
        return out;
    }
    // One query for the radio data of the range of play IDs.
    const auto [low, high] = std::minmax_element(
        out.begin(), out.end(), [](const AirPlay& a, const AirPlay& b) { return a.play_id < b.play_id; });
    auto rows = library_->connection().query(
        "SELECT play_id, category, kind, request, requested_by FROM air_play WHERE play_id >= ? AND play_id <= ?",
        {low->play_id, high->play_id});
    if (!rows.ok()) {
        return rows.error();
    }
    std::unordered_map<library::PlayId, const std::vector<db::Value>*> details;
    for (const auto& row : rows.value().rows) {
        if (const auto* id = std::get_if<s64>(&row[0])) {
            details.emplace(*id, &row);
        }
    }
    const auto text = [](const db::Value& v) {
        const auto* s = std::get_if<std::string>(&v);
        return s != nullptr ? *s : std::string();
    };
    const auto number = [](const db::Value& v) {
        const auto* n = std::get_if<s64>(&v);
        return n != nullptr ? *n : s64{0};
    };
    for (auto& p : out) {
        const auto found = details.find(p.play_id);
        if (found == details.end()) {
            continue;
        }
        const auto& row = *found->second;
        p.category = text(row[1]);
        const s64 kind = number(row[2]);
        p.kind = kind >= 0 && kind <= static_cast<s64>(TrackKind::voice_track) ? static_cast<TrackKind>(kind)
                                                                               : TrackKind::song;
        p.request = number(row[3]) != 0;
        p.requested_by = text(row[4]);
    }
    return out;
}

/// Reads the statistics of the track in the program "air".
Result<library::PlayStats> Catalog::play_stats(u64 id) {
    return library_->play_stats(library::apps::air, static_cast<library::TrackId>(id));
}

/// Searches the library and converts the IDs.
Result<std::vector<u64>> Catalog::search(std::string_view text) {
    auto ids = library_->search(text);
    if (!ids.ok()) {
        return ids.error();
    }
    std::vector<u64> out;
    out.reserve(ids.value().size());
    for (const auto id : ids.value()) {
        out.push_back(static_cast<u64>(id));
    }
    return out;
}

}  // namespace dc::air
