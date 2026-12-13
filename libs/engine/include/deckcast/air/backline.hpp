// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The link to the station server (DeckCast Backline). Air is the studio client of Backline: the
/// server holds the calendar, the library and the rundown, and Air plays them. Air never waits for
/// the server to stay on air. Milestone 1 has the settings and the state check; the rundown and the
/// commands come when the API of Backline (phase S1) exists.

#include <deckcast/base/types.hpp>

#include <memory>
#include <string>
#include <string_view>

namespace dc::net {
class HttpClient;
}

namespace dc::air {

/// The connection settings of the station server.
struct BacklineSettings {
    bool enabled{false};  ///< Connect to the server.
    std::string url;      ///< The address of the server, for example "https://backline.station.lan".
    std::string token;    ///< The token of this studio.
    std::string channel;  ///< The channel that this studio plays, for example "fm".
};

/// The state of a link to a server.
enum class LinkState {
    off,      ///< The link is not configured or turned off.
    online,   ///< The server answered the last check.
    offline,  ///< The server did not answer. Air continues on its own.
};

/// Gives the English name of a state, for example "Online".
[[nodiscard]] std::string_view to_string(LinkState state) noexcept;

/// The link to Backline. Call it from a worker thread: check() does network I/O.
class BacklineLink {
public:
    /// Makes the link. The client sends the requests.
    BacklineLink(BacklineSettings settings, std::shared_ptr<net::HttpClient> client);

    /// Asks the server for its state (GET /api/v1/status) and keeps the result.
    LinkState check();

    /// Gives the result of the last check.
    [[nodiscard]] LinkState state() const noexcept { return state_; }

    /// Gives the server version, or the cause of the last failure.
    [[nodiscard]] const std::string& message() const noexcept { return message_; }

    /// Gives the settings.
    [[nodiscard]] const BacklineSettings& settings() const noexcept { return settings_; }

private:
    BacklineSettings settings_;
    std::shared_ptr<net::HttpClient> client_;
    LinkState state_{LinkState::off};
    std::string message_;
};

}  // namespace dc::air
