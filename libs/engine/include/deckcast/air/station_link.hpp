// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The base class of the links of Air to the servers of the station. dc_client does the requests and keeps the state.

#include <deckcast/client/server_link.hpp>

#include <memory>
#include <string>

namespace dc::air {

/// A link that shows the name of its server and the version, for example "Keep 0.1.0".
class StationLink : public client::ServerLink {
protected:
    /// Makes the link. product is the name of the server.
    StationLink(client::LinkSettings settings, std::shared_ptr<net::HttpClient> client, std::string product);

    /// Reads the version. A server that gives no version is "Online".
    [[nodiscard]] Result<std::string> read_status(const std::string& body) override;

private:
    std::string product_;
};

}  // namespace dc::air
