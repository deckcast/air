// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/station_link.hpp>

#include <nlohmann/json.hpp>

#include <utility>

namespace dc::air {

/// Keeps the name.
StationLink::StationLink(client::LinkSettings settings, std::shared_ptr<net::HttpClient> client, std::string product)
    : ServerLink(std::move(settings), std::move(client)), product_(std::move(product)) {}

/// An answer that is not JSON is also a sign that the server is there.
Result<std::string> StationLink::read_status(const std::string& body) {
    const auto json = nlohmann::json::parse(body, nullptr, false);
    const auto version = json.is_object() ? json.find("version") : json.end();
    if (version == json.end() || !version->is_string() || version->get<std::string>().empty()) {
        return std::string("Online");
    }
    return product_ + " " + version->get<std::string>();
}

}  // namespace dc::air
