// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The page Live talk of the settings window.

#include <deckcast/air/talk_bus.hpp>
#include <deckcast/air/talk_settings.hpp>
#include <deckcast/app/settings_window.hpp>
#include <deckcast/audio/device.hpp>

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace dc::air::app {

/// The sound devices that the person can select.
struct TalkDevices {
    std::vector<audio::DeviceInfo> inputs;   ///< The microphones and the line inputs.
    std::vector<audio::DeviceInfo> outputs;  ///< The devices for the headphones.
};

/// Asks the system for the sound devices. A system without audio gives empty lists.
[[nodiscard]] TalkDevices talk_devices();

/// The fields for the broadcast delay, the headphones and the inputs of the talk mixer.
class TalkPage final : public dc::app::SettingsPage {
public:
    /// The name of the page, to open the settings window at it.
    static constexpr const char* kName = "Live talk";

    /// Tells if the program accepts the settings now. An empty text means yes.
    using Accept = std::function<std::string(const TalkSettings&)>;
    /// Uses and saves the settings.
    using Save = std::function<void(const TalkSettings&)>;

    /// Makes the page.
    /// @param settings  The present settings.
    /// @param devices   The devices to select from.
    /// @param accept    The last check before the save.
    /// @param save      The function that gets the new settings.
    TalkPage(TalkSettings settings, TalkDevices devices, Accept accept, Save save);

    /// Adds the fields.
    void build(dc::app::Form& form) override;
    /// Checks the numbers and the names.
    [[nodiscard]] std::string check() const override;
    /// Gives the settings to the program.
    void save() override;

private:
    /// The fields of one input.
    struct InputFields {
        ui::Dropdown* kind{nullptr};
        ui::TextField* name{nullptr};
        ui::Dropdown* device{nullptr};
        ui::TextField* channel{nullptr};
        ui::CheckBox* stereo{nullptr};
        ui::CheckBox* voice{nullptr};
        TalkInput start;  ///< The values that the page started with.
    };

    /// Adds the fields of one input.
    void build_input(dc::app::Form& form, usize index);

    /// Reads the fields.
    /// @param[out] problem  A text for the person when a field is not a number.
    [[nodiscard]] TalkSettings read(std::string& problem) const;

    TalkSettings settings_;
    TalkDevices devices_;
    Accept accept_;
    Save save_;
    ui::TextField* delay_{nullptr};
    ui::TextField* dump_{nullptr};
    ui::TextField* stretch_{nullptr};
    ui::TextField* talk_over_{nullptr};
    ui::CheckBox* callers_need_delay_{nullptr};
    ui::CheckBox* headphones_{nullptr};
    ui::Dropdown* headphones_device_{nullptr};
    std::array<InputFields, kTalkChannels> inputs_{};
};

}  // namespace dc::air::app
