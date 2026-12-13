// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/backline.hpp>
#include <deckcast/net/http.hpp>

#include <nlohmann/json.hpp>

#include <utility>

namespace dc::air {

/// Gives the name that the window shows.
std::string_view to_string(LinkState state) noexcept {
    switch (state) {
        case LinkState::off: return "Off";
        case LinkState::online: return "Online";
        case LinkState::offline: return "Offline";
    }
    return "Off";
}

/// Keeps the settings and the client.
BacklineLink::BacklineLink(BacklineSettings settings, std::shared_ptr<net::HttpClient> client)
    : settings_(std::move(settings)), client_(std::move(client)) {}

/// Sends GET /api/v1/status with the token. Any status below 400 is online.
LinkState BacklineLink::check() {
    if (!settings_.enabled || client_ == nullptr || settings_.url.empty()) {
        state_ = LinkState::off;
        message_ = "Off";
        return state_;
    }
    std::string base = settings_.url;
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    net::HttpRequest request;
    request.url = base + "/api/v1/status";
    request.headers = {{"Authorization", "Bearer " + settings_.token}};
    request.timeout = std::chrono::milliseconds(5000);
    auto response = client_->send(request);
    if (!response.ok()) {
        state_ = LinkState::offline;
        message_ = response.error().message;
        return state_;
    }
    if (response.value().status >= 400) {
        state_ = LinkState::offline;
        message_ = "The station server answered with status " + std::to_string(response.value().status) + ".";
        return state_;
    }
    const auto body = nlohmann::json::parse(response.value().body, nullptr, false);
    const std::string version = body.is_object() ? body.value("version", std::string{}) : std::string{};
    state_ = LinkState::online;
    message_ = version.empty() ? std::string("Online") : "Backline " + version;
    return state_;
}

}  // namespace dc::air
