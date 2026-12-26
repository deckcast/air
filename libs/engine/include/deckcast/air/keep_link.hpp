// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The link to the media server (DeckCast Keep), with the requests that Air uses. See the Keep API, version 1.

#include <deckcast/air/station_link.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>

#include <filesystem>
#include <memory>

namespace dc::air {

/// The connection settings of the media server. The token has the reader role ("keep_...").
struct KeepSettings : client::LinkSettings {
    u64 host{0};                         ///< The host ID of this computer in Keep. 0 when it has none.
    std::filesystem::path cache_folder;  ///< The folder for downloaded files.
};

/// The link to Keep. Call its functions from a worker thread, because they wait for the network.
class KeepLink final : public StationLink {
public:
    /// Makes the link. The client sends the requests.
    KeepLink(const KeepSettings& settings, std::shared_ptr<net::HttpClient> client);

    /// Asks for the path of a file on a host (POST /resolve). Gives an empty path when the host cannot read a replica.
    [[nodiscard]] Result<std::filesystem::path> path_on_host(u64 file_id, u64 host);

    /// Downloads a file (GET /files/{id}/content).
    [[nodiscard]] Result<void> download_file(u64 file_id, const std::filesystem::path& target);
};

}  // namespace dc::air
