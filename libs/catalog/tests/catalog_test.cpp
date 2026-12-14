// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/catalog.hpp>

#include <gtest/gtest.h>

namespace dc::air {
namespace {

/// Makes a library track with tags.
library::Track library_track(std::string path, std::string title, std::string artist) {
    library::Track t;
    t.path = path;
    t.title = std::move(title);
    t.artist = std::move(artist);
    t.album = "Album";
    t.genre = "Pop";
    t.length_ms = 200000;
    return t;
}

/// Opens a catalog in memory and stops the test when it fails.
std::unique_ptr<Catalog> memory_catalog() {
    auto catalog = Catalog::open_memory();
    EXPECT_TRUE(catalog.ok()) << catalog.error().message;
    return catalog.ok() ? std::move(catalog).value() : nullptr;
}

/// Checks Catalog: the library cues become the Air markers.
TEST(Catalog, CuesBecomeMarkers) {
    auto source = library_track("/m/a.flac", "A", "B");
    source.id = 7;
    source.grouping = "Power";
    const std::vector<library::Cue> cues{
        {library::CueKind::load, -1, 120.4, {}, {}, {}},
        {library::CueKind::memory, -1, 9000.0, {}, "Intro", {}},
        {library::CueKind::fade_out, -1, 190000.0, {}, {}, {}},
        {library::CueKind::memory, -1, 198500.0, {}, "Cue out", {}},
        {library::CueKind::hot, 0, 5000.0, {}, "Drop", {}},
    };
    const auto t = track_from_library(source, cues);
    EXPECT_EQ(t.id, 7U);
    EXPECT_EQ(t.category, "Power");
    EXPECT_EQ(t.duration_ms, 200000);
    EXPECT_EQ(t.cue_in_ms, 120);
    EXPECT_EQ(t.intro_ms, 9000);
    EXPECT_EQ(t.outro_ms, 190000);
    EXPECT_EQ(t.cue_out_ms, 198500);
    EXPECT_EQ(t.kind, TrackKind::song);
}

/// Checks Catalog: the genre gives the category when the grouping is empty, and it gives the kind.
TEST(Catalog, GenreGivesCategoryAndKind) {
    auto source = library_track("/m/j.wav", "ID", "Station");
    source.genre = "jingle";
    const auto t = track_from_library(source, {});
    EXPECT_EQ(t.category, "jingle");
    EXPECT_EQ(t.kind, TrackKind::jingle);
}

/// Checks Catalog: the markers replace only Air's cues.
TEST(Catalog, MarkersKeepOtherCues) {
    std::vector<library::Cue> cues{
        {library::CueKind::hot, 0, 5000.0, {}, "Drop", {}},
        {library::CueKind::load, -1, 300.0, {}, {}, {}},
        {library::CueKind::memory, -1, 7000.0, {}, "Intro", {}},
    };
    Track t;
    t.cue_in_ms = 450;
    t.outro_ms = 180000;
    markers_to_cues(t, cues);
    ASSERT_EQ(cues.size(), 3U);
    EXPECT_EQ(cues[0].kind, library::CueKind::hot);
    EXPECT_EQ(cues[1].kind, library::CueKind::load);
    EXPECT_DOUBLE_EQ(cues[1].start_ms, 450.0);
    EXPECT_EQ(cues[2].kind, library::CueKind::fade_out);
}

/// Checks Catalog: save writes the tags and the markers, and tracks reads them again.
TEST(Catalog, SaveAndRead) {
    auto catalog = memory_catalog();
    ASSERT_TRUE(catalog);
    auto id = catalog->library().add_track(library_track("/m/a.flac", "Old", "Artist"));
    ASSERT_TRUE(id.ok()) << id.error().message;

    auto found = catalog->find(static_cast<u64>(id.value()));
    ASSERT_TRUE(found.ok());
    ASSERT_TRUE(found.value());
    Track t = *found.value();
    EXPECT_EQ(t.category, "Pop");
    t.title = "New";
    t.category = "Recurrent";
    t.cue_in_ms = 250;
    t.intro_ms = 12000;
    t.outro_ms = 185000;
    t.cue_out_ms = 199000;
    ASSERT_TRUE(catalog->save(t).ok());

    auto all = catalog->tracks();
    ASSERT_TRUE(all.ok());
    ASSERT_EQ(all.value().size(), 1U);
    const auto& back = all.value()[0];
    EXPECT_EQ(back.title, "New");
    EXPECT_EQ(back.category, "Recurrent");
    EXPECT_EQ(back.cue_in_ms, 250);
    EXPECT_EQ(back.intro_ms, 12000);
    EXPECT_EQ(back.outro_ms, 185000);
    EXPECT_EQ(back.cue_out_ms, 199000);

    // A category that is the genre does not go into the grouping.
    Track same = back;
    same.category = "Pop";
    ASSERT_TRUE(catalog->save(same).ok());
    auto stored = catalog->library().find_track(id.value());
    ASSERT_TRUE(stored.ok());
    EXPECT_EQ(stored.value()->grouping, "Pop");
}

/// Checks Catalog: save of a track that the library does not have gives not_found.
TEST(Catalog, SaveUnknownTrack) {
    auto catalog = memory_catalog();
    ASSERT_TRUE(catalog);
    Track t;
    t.id = 99;
    const auto saved = catalog->save(t);
    ASSERT_FALSE(saved.ok());
    EXPECT_EQ(saved.error().code, ErrorCode::not_found);
    auto found = catalog->find(99);
    ASSERT_TRUE(found.ok());
    EXPECT_FALSE(found.value());
}

/// Checks Catalog: a play goes into Air's log, and the statistics of the shared library do not change.
TEST(Catalog, PlaysStaySeparate) {
    auto catalog = memory_catalog();
    ASSERT_TRUE(catalog);
    auto id = catalog->library().add_track(library_track("/m/b.flac", "Song", "Band"));
    ASSERT_TRUE(id.ok());
    // A play by a different program.
    library::PlayRecord floor_play;
    floor_play.app = std::string(library::apps::floor);
    floor_play.track = id.value();
    floor_play.played_at_ms = 1'000;
    floor_play.source = "deck1";
    ASSERT_TRUE(catalog->library().record_play(floor_play).ok());

    auto found = catalog->find(static_cast<u64>(id.value()));
    ASSERT_TRUE(found.ok() && found.value());
    Track t = *found.value();
    t.request = true;
    t.requested_by = "Sam";
    ASSERT_TRUE(catalog->record_play(t, 2'000).ok());
    ASSERT_TRUE(catalog->record_play(t, 3'000).ok());

    const auto floor_stats = catalog->library().play_stats(library::apps::floor, id.value());
    ASSERT_TRUE(floor_stats.ok());
    EXPECT_EQ(floor_stats.value().play_count, 1);
    EXPECT_EQ(floor_stats.value().last_played_ms, 1'000);
    const auto floor_history =
        catalog->library().history(library::HistoryQuery{std::string(library::apps::floor), {}, {}, 100});
    ASSERT_TRUE(floor_history.ok());
    ASSERT_EQ(floor_history.value().size(), 1U);
    EXPECT_EQ(floor_history.value()[0].source, "deck1");

    const auto stats = catalog->play_stats(t.id);
    ASSERT_TRUE(stats.ok());
    EXPECT_EQ(stats.value().play_count, 2);
    EXPECT_EQ(stats.value().last_played_ms, 3'000);
    auto other = catalog->library().add_track(library_track("/m/c.flac", "Other", "Band"));
    ASSERT_TRUE(other.ok());
    const auto none = catalog->play_stats(static_cast<u64>(other.value()));
    ASSERT_TRUE(none.ok());
    EXPECT_EQ(none.value().play_count, 0);
    EXPECT_FALSE(none.value().last_played_ms);
}

/// Checks Catalog: plays_since gives the newest plays in time order, with items that are not in the library.
TEST(Catalog, PlaysSince) {
    auto catalog = memory_catalog();
    ASSERT_TRUE(catalog);
    Track jingle;
    jingle.title = "Station ID";
    jingle.kind = TrackKind::jingle;
    for (s64 at = 1'000; at <= 5'000; at += 1'000) {
        jingle.category = "c" + std::to_string(at);
        ASSERT_TRUE(catalog->record_play(jingle, at).ok());
    }
    auto plays = catalog->plays_since(2'000, 3);
    ASSERT_TRUE(plays.ok()) << plays.error().message;
    ASSERT_EQ(plays.value().size(), 3U);
    EXPECT_EQ(plays.value()[0].played_at_ms, 3'000);
    EXPECT_EQ(plays.value()[2].played_at_ms, 5'000);
    EXPECT_EQ(plays.value()[2].track_id, 0U);
    EXPECT_EQ(plays.value()[2].kind, TrackKind::jingle);
    EXPECT_EQ(plays.value()[2].title, "Station ID");
    auto all = catalog->plays_since(0);
    ASSERT_TRUE(all.ok());
    ASSERT_EQ(all.value().size(), 5U);
    EXPECT_EQ(all.value()[0].category, "c1000");
    EXPECT_EQ(all.value()[4].category, "c5000");
}

/// Checks Catalog: search finds a track by its artist.
TEST(Catalog, Search) {
    auto catalog = memory_catalog();
    ASSERT_TRUE(catalog);
    ASSERT_TRUE(catalog->library().add_track(library_track("/m/1.flac", "Blue", "Ocean")).ok());
    auto second = catalog->library().add_track(library_track("/m/2.flac", "Red", "Desert"));
    ASSERT_TRUE(second.ok());
    auto ids = catalog->search("desert");
    ASSERT_TRUE(ids.ok()) << ids.error().message;
    ASSERT_EQ(ids.value().size(), 1U);
    EXPECT_EQ(ids.value()[0], static_cast<u64>(second.value()));
}

}  // namespace
}  // namespace dc::air
