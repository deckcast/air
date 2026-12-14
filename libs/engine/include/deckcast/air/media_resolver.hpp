// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// Finds the audio file of a track: on a local disk, or through the media server (DeckCast Keep).

#include <deckcast/air/track.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>

#include <filesystem>
#include <memory>
#include <string>

namespace dc::net {
class HttpClient;
}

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

/// The connection settings of the media server. See the Keep API, version 1.
struct KeepSettings {
    bool enabled{false};                 ///< Use the media server.
    std::string url;                     ///< The address of keepd, for example "https://keep.station.lan:8443".
    std::string token;                   ///< A token with the reader role ("keep_...").
    u64 host{0};                         ///< The host ID of this computer in Keep. 0 when it has none.
    std::filesystem::path cache_folder;  ///< The folder for downloaded files.
};

/// The state of the media server, from GET /api/v1/status.
struct KeepStatus {
    bool online{false};   ///< The server answered.
    std::string message;  ///< The version of the server, or the cause of the failure.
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

    /// Asks the server for its state.
    [[nodiscard]] KeepStatus status();

    /// Gives the file in the cache folder for a Keep file ID. The file can be missing.
    [[nodiscard]] std::filesystem::path cache_file(u64 file_id, const std::filesystem::path& name) const;

    /// Gives the settings.
    [[nodiscard]] const KeepSettings& settings() const noexcept { return settings_; }

private:
    /// Asks Keep for the path of a file on this host. Gives an empty path when Keep has none.
    [[nodiscard]] Result<std::filesystem::path> ask_path(u64 file_id);

    /// Downloads a file into the cache folder.
    [[nodiscard]] Result<std::filesystem::path> download(u64 file_id, const std::filesystem::path& name);

    /// Gives the full URL of an API path, for example "/resolve".
    [[nodiscard]] std::string api_url(const std::string& path) const;

    KeepSettings settings_;
    std::shared_ptr<net::HttpClient> client_;
};

}  // namespace dc::air
