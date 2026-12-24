// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors
#pragma once

/// @file
/// The page Connections of the settings window.

#include <deckcast/air/backline.hpp>
#include <deckcast/air/media_resolver.hpp>
#include <deckcast/app/settings_window.hpp>

#include <functional>
#include <string>

namespace dc::air::app {

/// The fields for the media server and the station server.
class ConnectionsPage final : public dc::app::SettingsPage {
public:
    /// The name of the page, to open the settings window at it.
    static constexpr const char* kName = "Connections";

    /// Makes the page. The settings must live longer than the page. saved runs after the page changed them.
    ConnectionsPage(KeepSettings& keep, BacklineSettings& backline, std::function<void()> saved);

    /// Adds the fields.
    void build(dc::app::Form& form) override;
    /// Checks that a server that is on has an address, and that the host ID is a number.
    [[nodiscard]] std::string check() const override;
    /// Copies the fields to the settings.
    void save() override;

private:
    KeepSettings& keep_;
    BacklineSettings& backline_;
    std::function<void()> saved_;
    ui::CheckBox* keep_on_{nullptr};
    ui::TextField* keep_url_{nullptr};
    ui::TextField* keep_token_{nullptr};
    ui::TextField* keep_host_{nullptr};
    ui::CheckBox* backline_on_{nullptr};
    ui::TextField* backline_url_{nullptr};
    ui::TextField* backline_token_{nullptr};
    ui::TextField* backline_channel_{nullptr};
};

}  // namespace dc::air::app
