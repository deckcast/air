// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "media.hpp"

#include <gtest/gtest.h>

#include <fstream>

namespace dc::air::app {
namespace {

/// Checks Media: track from file name.
TEST(Media, TrackFromFileName) {
    const Track a = track_from_file("/music/Night Shift - Signal Fire.flac");
    EXPECT_EQ(a.artist, "Night Shift");
    EXPECT_EQ(a.title, "Signal Fire");
    const Track b = track_from_file("/music/untitled.mp3");
    EXPECT_EQ(b.artist, "");
    EXPECT_EQ(b.title, "untitled");
}

/// Checks Media: audio files of a folder.
TEST(Media, AudioFilesOfAFolder) {
    const auto dir = std::filesystem::temp_directory_path() / "air-tests" / "media";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "b.FLAC") << "x";
    std::ofstream(dir / "a.mp3") << "x";
    std::ofstream(dir / "notes.txt") << "x";
    const auto files = audio_files({dir, dir / "notes.txt", "/x/c.wav"});
    ASSERT_EQ(files.size(), 3U);
    EXPECT_EQ(files[0].filename(), "a.mp3");
    EXPECT_EQ(files[1].filename(), "b.FLAC");
    EXPECT_EQ(files[2].filename(), "c.wav");
}

/// Checks Media: demo tone has the length.
TEST(Media, DemoToneHasTheLength) {
    const auto open = demo_opener();
    auto reader = open("demo:1500:440", 48000, 2);
    ASSERT_TRUE(reader.ok());
    EXPECT_EQ(reader.value()->length(), 72000);
}

/// Checks Media: switch resolver passes demo paths.
TEST(Media, SwitchResolverPassesDemoPaths) {
    SwitchResolver r(std::make_shared<LocalResolver>());
    Track t;
    t.file = "demo:100:440";
    EXPECT_TRUE(r.resolve(t).ok());
    t.file = "/no/such/file.flac";
    EXPECT_FALSE(r.resolve(t).ok());
}

/// Checks Media: demo library has categories.
TEST(Media, DemoLibraryHasCategories) {
    EXPECT_EQ(demo_library().size(), 10U);
    EXPECT_EQ(demo_carts().size(), 8U);
}

/// Checks Media: marker texts go both ways.
TEST(Media, MarkerText) {
    EXPECT_EQ(marker_text(0), "");
    EXPECT_EQ(marker_text(12500), "12.500");
    EXPECT_EQ(marker_text(62005), "62.005");
    EXPECT_EQ(parse_marker(""), 0);
    EXPECT_EQ(parse_marker(" 12.5 "), 12500);
    EXPECT_EQ(parse_marker("12"), 12000);
    EXPECT_EQ(parse_marker("1:02.25"), 62250);
    EXPECT_EQ(parse_marker(".5"), 500);
    EXPECT_EQ(parse_marker(marker_text(62005)), 62005);
    EXPECT_FALSE(parse_marker("abc").has_value());
    EXPECT_FALSE(parse_marker("-3").has_value());
    EXPECT_FALSE(parse_marker("1.2345").has_value());
    EXPECT_FALSE(parse_marker("1.").has_value());
    EXPECT_FALSE(parse_marker(".").has_value());
}

/// Checks Media: check_markers finds markers in the wrong order.
TEST(Media, CheckMarkers) {
    Track t;
    t.duration_ms = 200000;
    EXPECT_EQ(check_markers(t), "");
    t.cue_in_ms = 1000;
    t.intro_ms = 9000;
    t.outro_ms = 190000;
    t.cue_out_ms = 198000;
    EXPECT_EQ(check_markers(t), "");
    t.cue_out_ms = 500;
    EXPECT_FALSE(check_markers(t).empty());
    t.cue_out_ms = 198000;
    t.intro_ms = 800;
    EXPECT_FALSE(check_markers(t).empty());
    t.intro_ms = 9000;
    t.outro_ms = 199000;
    EXPECT_FALSE(check_markers(t).empty());
    t.outro_ms = 190000;
    t.cue_in_ms = 250000;
    EXPECT_FALSE(check_markers(t).empty());
}

}  // namespace
}  // namespace dc::air::app
