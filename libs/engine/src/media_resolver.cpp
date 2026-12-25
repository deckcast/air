// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/media_resolver.hpp>
#include <deckcast/base/path.hpp>

#include <system_error>
#include <utility>

namespace dc::air {

/// Checks that the file exists.
Result<std::filesystem::path> LocalResolver::resolve(const Track& track) {
    std::error_code ec;
    if (track.file.empty() || !std::filesystem::is_regular_file(track.file, ec)) {
        return Error{ErrorCode::not_found, "The file " + path_to_utf8(track.file) + " does not exist."};
    }
    return track.file;
}

/// Keeps the settings and the client.
KeepResolver::KeepResolver(KeepSettings settings, std::shared_ptr<net::HttpClient> client)
    : settings_(std::move(settings)), link_(settings_, std::move(client)) {}

/// Names the copy "<id>" with the extension of the track file, so that FFmpeg sees the format.
std::filesystem::path KeepResolver::cache_file(u64 file_id, const std::filesystem::path& name) const {
    return settings_.cache_folder / (std::to_string(file_id) + path_to_utf8(name.extension()));
}

/// Order: the local file, the path that Keep gives for this host, a cached copy, a new download.
Result<std::filesystem::path> KeepResolver::resolve(const Track& track) {
    std::error_code ec;
    if (!track.file.empty() && std::filesystem::is_regular_file(track.file, ec)) {
        return track.file;
    }
    if (!track.keep_file) {
        return Error{ErrorCode::not_found, "The file " + path_to_utf8(track.file) + " does not exist."};
    }
    if (!settings_.enabled) {
        return Error{ErrorCode::unsupported, "The track is on the media server, and the media server is off."};
    }
    const u64 id = *track.keep_file;
    if (settings_.host != 0) {
        auto path = link_.path_on_host(id, settings_.host);
        if (!path.ok()) {
            return path.error();
        }
        if (!path.value().empty() && std::filesystem::is_regular_file(path.value(), ec)) {
            return path;
        }
    }
    const auto cached = cache_file(id, track.file);
    if (std::filesystem::is_regular_file(cached, ec)) {
        return cached;
    }
    return download(id, track.file);
}

/// Downloads to the cache folder. The HTTP client writes a ".part" file first.
Result<std::filesystem::path> KeepResolver::download(u64 file_id, const std::filesystem::path& name) {
    std::error_code ec;
    std::filesystem::create_directories(settings_.cache_folder, ec);
    if (ec) {
        return Error{ErrorCode::io, "Cannot make the cache folder " + path_to_utf8(settings_.cache_folder) + "."};
    }
    const auto target = cache_file(file_id, name);
    if (const auto result = link_.download_file(file_id, target); !result) {
        return result.error();
    }
    return target;
}

}  // namespace dc::air
