// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The link to the station server (DeckCast Backline). Air is the studio client of Backline: the
/// server holds the calendar, the library and the rundown, and Air plays them. Air never waits for
/// the server to stay on air. Milestone 1 has the settings and the state check; the rundown and the
/// commands come when the API of Backline (phase S1) exists.

#include <deckcast/air/station_link.hpp>

#include <memory>
#include <string>

namespace dc::air {

/// The connection settings of the station server. The token is the token of this studio.
struct BacklineSettings : client::LinkSettings {
    std::string channel;  ///< The channel that this studio plays, for example "fm".
};

/// The link to Backline. Call check() from a worker thread, because it waits for the network.
class BacklineLink final : public StationLink {
public:
    /// Makes the link. The client sends the requests.
    BacklineLink(const BacklineSettings& settings, std::shared_ptr<net::HttpClient> client);
};

}  // namespace dc::air
