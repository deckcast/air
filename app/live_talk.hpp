// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The panels of the Live talk view: the broadcast delay, the talk mixer, and the guests and calls.

#include <deckcast/air/live_desk.hpp>
#include <deckcast/ui/ui.hpp>

#include <functional>
#include <string>
#include <vector>

namespace dc::air::app {

/// Fills three panels and keeps them up to date. The window owns the panels. All functions are for the UI thread.
class LiveTalk {
public:
    /// What the panels need from the window.
    struct Host {
        std::function<s64()> now_ms;                       ///< Gives the time, in ms, UTC.
        std::function<void(const Result<void>&)> report;   ///< Shows an error to the person.
        std::function<void(std::string)> tell;             ///< Shows a message to the person.
        std::function<void()> open_settings;               ///< Opens the settings of the Live talk view.
        std::function<void(const TalkSettings&)> changed;  ///< Saves the settings after a move of a fader.
    };

    /// Keeps the desk, which must exist as long as the panels.
    LiveTalk(LiveDesk& desk, ui::Root& root, Host host);

    /// Fills the panel of the broadcast delay.
    void build_delay(ui::Stack& body);
    /// Fills the panel of the talk mixer.
    void build_mixer(ui::Stack& body);
    /// Fills the panel of the guests and the calls.
    void build_guests(ui::Stack& body);

    /// Makes the channels and the guests again, after a change of the inputs. Build the panels first.
    void rebuild();

    /// Updates all values that change with time.
    void update();

    /// Puts the first host microphone on air, or takes it off.
    void toggle_mic();

    /// Removes the last seconds from the program.
    void dump();

private:
    /// The widgets of one channel of the mixer.
    struct Strip {
        ui::Label* source{nullptr};
        ui::LevelMeter* meter{nullptr};
        ui::ToggleButton* on{nullptr};
        ui::ToggleButton* listen{nullptr};
    };

    /// The widgets of one guest.
    struct GuestRow {
        usize input{0};
        ui::Label* name{nullptr};
        ui::Label* state{nullptr};
        ui::Label* note{nullptr};
        ui::Button* action{nullptr};
    };

    /// Adds one channel to the mixer.
    void add_strip(ui::Stack& row, usize input);
    /// Adds one guest.
    void add_guest_row(usize input);
    /// Does the next step for a guest: ready, on air, or off air.
    void act_on_guest(usize input);
    /// Shows the editor for the name and the note of a guest.
    void edit_guest(usize input);
    /// Updates the panel of the delay.
    void update_delay(s64 now_ms);
    /// Updates one guest.
    void update_guest(const GuestRow& row, s64 now_ms);

    LiveDesk& desk_;
    ui::Root& root_;
    Host host_;
    ui::Label* delay_state_{nullptr};
    ui::Label* delay_depth_{nullptr};
    ui::ProgressBar* delay_bar_{nullptr};
    ui::Label* delay_note_{nullptr};
    ui::Button* dump_{nullptr};
    ui::Button* build_{nullptr};
    ui::Button* exit_{nullptr};
    ui::Stack* strips_box_{nullptr};
    ui::Stack* guests_box_{nullptr};
    std::vector<Strip> strips_;
    std::vector<GuestRow> guests_;
};

}  // namespace dc::air::app
