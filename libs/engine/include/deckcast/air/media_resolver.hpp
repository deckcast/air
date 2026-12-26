// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// Finds the audio file of a track: on a local disk, or through the media server (DeckCast Keep).

#include <deckcast/air/keep_link.hpp>
#include <deckcast/air/track.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>

#include <filesystem>
#include <memory>

namespace dc::air {

/// Gives the local file that the decks play for a track. Call it from a worker thread, not from the
/// audio thread: a resolver can do network I/O.
class MediaResolver {
public:
    /// Destroys the resolver.
    virtual ~MediaResolver() = default;

    /// Gives a local file with the audio of the track.
    [[nodiscard]] virtual Result<std::filesystem::path> resolve(const Track& track) = 0;

protected:
    /// Makes the resolver.
    MediaResolver() = default;
    /// Copies the resolver.
    MediaResolver(const MediaResolver&) = default;
    /// Copies the resolver.
    MediaResolver& operator=(const MediaResolver&) = default;
};

/// Uses Track::file. The file must exist.
class LocalResolver final : public MediaResolver {
public:
    /// Gives Track::file, or not_found when the file does not exist.
    [[nodiscard]] Result<std::filesystem::path> resolve(const Track& track) override;
};

/// Finds files through DeckCast Keep. For a track with a Keep file ID, it asks Keep for the path of the
/// file on this host (POST /resolve). When this host cannot read a replica, it downloads the file into
/// the cache folder (GET /files/{id}/content) and plays the copy. A track without a Keep file ID uses
/// its local file. Thread-safe when the HTTP client is thread-safe.
class KeepResolver final : public MediaResolver {
public:
    /// Makes the resolver. The client sends the requests.
    KeepResolver(KeepSettings settings, std::shared_ptr<net::HttpClient> client);

    /// Gives the local file of the track. See the class description.
    [[nodiscard]] Result<std::filesystem::path> resolve(const Track& track) override;

    /// Gives the file in the cache folder for a Keep file ID. The file can be missing.
    [[nodiscard]] std::filesystem::path cache_file(u64 file_id, const std::filesystem::path& name) const;

    /// Gives the settings.
    [[nodiscard]] const KeepSettings& settings() const noexcept { return settings_; }

private:
    /// Downloads a file into the cache folder.
    [[nodiscard]] Result<std::filesystem::path> download(u64 file_id, const std::filesystem::path& name);

    KeepSettings settings_;
    KeepLink link_;
};

}  // namespace dc::air
