// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The media of the window program: tracks from files, the demo tones, and a resolver that the
/// Connections dialog can replace while the studio runs.

#include <deckcast/air/media_resolver.hpp>
#include <deckcast/air/studio.hpp>
#include <deckcast/air/talk_settings.hpp>
#include <deckcast/air/track.hpp>

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dc::air::app {

/// Makes a track from an audio file. A file name "Artist - Title.ext" gives the artist and the title.
[[nodiscard]] Track track_from_file(const std::filesystem::path& file);

/// Gives the files of a list that have an audio extension, with the files in folders (not recursive).
[[nodiscard]] std::vector<std::filesystem::path> audio_files(const std::vector<std::filesystem::path>& paths);

/// Gives the demo library: tracks with "demo:" paths, which demo_opener() plays as tones.
[[nodiscard]] std::vector<Track> demo_library();

/// Gives the demo carts.
[[nodiscard]] std::vector<Track> demo_carts();

/// Gives the inputs of the talk mixer for the demo: a host, two guests and two telephone lines.
[[nodiscard]] TalkSettings demo_talk();

/// Gives an opener that plays "demo:<ms>:<hz>" paths as tones and opens other files with FFmpeg.
[[nodiscard]] ReaderOpener demo_opener();

/// Gives a marker as seconds with three decimals for the song information editor, for example "12.500".
/// The value 0 (not set) gives an empty text.
[[nodiscard]] std::string marker_text(s64 ms);

/// Reads a marker that the user typed in seconds, for example "12.5" or "1:02.25". An empty text gives 0
/// (not set). A text that is not a time, or a negative time, gives no value.
[[nodiscard]] std::optional<s64> parse_marker(std::string_view text);

/// Checks the markers of a track against its length and against each other. Gives an empty text when they
/// are correct, or one sentence about the first problem.
[[nodiscard]] std::string check_markers(const Track& track);

/// A resolver that gives the work to another resolver, which the window can replace at any time.
class SwitchResolver final : public MediaResolver {
public:
    /// Makes the resolver with a first resolver.
    explicit SwitchResolver(std::shared_ptr<MediaResolver> inner) : inner_(std::move(inner)) {}

    /// Replaces the resolver. A resolve that runs finishes with the old one.
    void replace(std::shared_ptr<MediaResolver> inner);

    /// Gives a demo path as it is, and other tracks to the inner resolver.
    [[nodiscard]] Result<std::filesystem::path> resolve(const Track& track) override;

private:
    std::mutex mutex_;
    std::shared_ptr<MediaResolver> inner_;
};

}  // namespace dc::air::app
