// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "connections_page.hpp"

#include <charconv>
#include <optional>
#include <utility>

namespace dc::air::app {

namespace {

/// Reads the host ID. An empty text is 0: this computer has no ID. Gives no value for a text that is not a number.
std::optional<u64> parse_host(const std::string& text) {
    u64 host = 0;
    if (text.empty()) {
        return host;
    }
    const char* end = text.data() + text.size();
    const auto [rest, error] = std::from_chars(text.data(), end, host);
    return error == std::errc{} && rest == end ? std::optional(host) : std::nullopt;
}

}  // namespace

/// Keeps the settings.
ConnectionsPage::ConnectionsPage(KeepSettings& keep, BacklineSettings& backline, std::function<void()> saved)
    : SettingsPage(kName), keep_(keep), backline_(backline), saved_(std::move(saved)) {}

/// Makes a group for each server.
void ConnectionsPage::build(dc::app::Form& form) {
    form.add_heading("Media server (DeckCast Keep)");
    form.add_note(
        "Air asks Keep for the path of each file on this computer. When this computer cannot read the storage, "
        "Air downloads the file into a cache and plays the copy.");
    keep_on_ = &form.add_check("Use the media server", keep_.enabled);
    keep_url_ = &form.add_text("Address", keep_.url, "https://keep.example.lan:8443");
    keep_token_ = &form.add_text("Token", keep_.token, "keep_...");
    keep_host_ = &form.add_text("Host ID", keep_.host == 0 ? std::string() : std::to_string(keep_.host),
                                "The ID of this computer in Keep");
    form.add_heading("Station server (DeckCast Backline)");
    form.add_note(
        "Air checks the link now. The rundown from the server and the commands come when the Backline API is "
        "ready. Air never waits for the server to stay on air.");
    backline_on_ = &form.add_check("Use the station server", backline_.enabled);
    backline_url_ = &form.add_text("Address", backline_.url, "https://backline.example.lan");
    backline_token_ = &form.add_text("Studio token", backline_.token);
    backline_channel_ = &form.add_text("Channel", backline_.channel, "For example fm");
}

/// A server that is off can have empty fields.
std::string ConnectionsPage::check() const {
    if (keep_on_->checked() && keep_url_->text().empty()) {
        return "Type the address of the media server, or turn it off.";
    }
    if (!parse_host(keep_host_->text())) {
        return "The host ID is not a number.";
    }
    if (backline_on_->checked() && backline_url_->text().empty()) {
        return "Type the address of the station server, or turn it off.";
    }
    return {};
}

/// The check already read the host ID.
void ConnectionsPage::save() {
    keep_.enabled = keep_on_->checked();
    keep_.url = keep_url_->text();
    keep_.token = keep_token_->text();
    keep_.host = parse_host(keep_host_->text()).value_or(0);
    backline_.enabled = backline_on_->checked();
    backline_.url = backline_url_->text();
    backline_.token = backline_token_->text();
    backline_.channel = backline_channel_->text();
    saved_();
}

}  // namespace dc::air::app
