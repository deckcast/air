// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The settings of Air, and their JSON file.

#include <deckcast/air/backline.hpp>
#include <deckcast/air/crossfade.hpp>
#include <deckcast/air/gap_killer.hpp>
#include <deckcast/air/media_resolver.hpp>
#include <deckcast/air/talk_settings.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/broadcast/rotation.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace dc::air {

/// All settings of Air.
struct Settings {
    CrossfadeSettings crossfade;                     ///< The transitions.
    GapSettings gaps;                                ///< The gap killer.
    std::vector<broadcast::CategoryWeight> weights;  ///< The Auto DJ category weights.
    broadcast::SeparationRules rules;                ///< The Auto DJ separation rules.
    f32 duck_gain{0.5F};                             ///< The gain of decks A and B under a cart.
    TalkSettings talk;                               ///< The Live talk view.
    KeepSettings keep;                               ///< The media server.
    BacklineSettings backline;                       ///< The station server.
};

/// Writes settings as JSON text.
[[nodiscard]] std::string to_json(const Settings& settings);

/// Reads settings from JSON text. Missing values keep their defaults.
[[nodiscard]] Result<Settings> settings_from_json(std::string_view text);

/// Gives the settings file: "air/settings.json" in the user settings folder.
[[nodiscard]] std::filesystem::path settings_file();

/// Reads a settings file. A missing file gives the defaults.
[[nodiscard]] Result<Settings> load_settings(const std::filesystem::path& file);

/// Writes a settings file and makes its folder.
[[nodiscard]] Result<void> save_settings(const Settings& settings, const std::filesystem::path& file);

}  // namespace dc::air
