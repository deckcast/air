// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "live_talk.hpp"

#include <deckcast/app/form.hpp>
#include <deckcast/base/text_format.hpp>

#include <algorithm>
#include <memory>
#include <utility>

namespace dc::air::app {

namespace {

using broadcast::DelayState;
using broadcast::GuestState;

/// Gives a time in seconds with one decimal, for example "18.4 s".
std::string tenths(s64 ms) {
    return std::to_string(ms / 1000) + "." + std::to_string(ms % 1000 / 100) + " s";
}

/// Gives the word for the state of the delay.
const char* delay_text(DelayState state, bool safe) {
    switch (state) {
        case DelayState::off: return "Off";
        case DelayState::building: return safe ? "Safe" : "Not safe yet";
        case DelayState::full: return "Safe";
        case DelayState::leaving: return "Goes away";
    }
    return "";
}

/// Gives the text of a guest state.
const char* guest_text(const broadcast::Guest& guest) {
    switch (guest.state) {
        case GuestState::invited: return "Not connected";
        case GuestState::waiting: return "Waits";
        case GuestState::ready: return "Ready";
        case GuestState::on_air: return guest.connected ? "ON AIR" : "Connection lost";
    }
    return "";
}

/// Gives the text of the button for the next step of a guest.
const char* action_text(GuestState state) {
    switch (state) {
        case GuestState::invited:
        case GuestState::waiting: return "Ready";
        case GuestState::ready: return "Put on air";
        case GuestState::on_air: return "Take off air";
    }
    return "";
}

/// Changes a text only when it is different, so that the window does not calculate its layout for each tick.
template <class W>
void show_text(W& widget, std::string text) {
    if (widget.text() != text) {
        widget.set_text(std::move(text));
    }
}

/// Adds a text for an empty panel, with a button to the settings.
void fill_empty(ui::Stack& box, const char* text, const std::function<void()>& open_settings) {
    box.emplace<ui::Label>(text, ui::TextRole::caption).set_wrap(true);
    auto& row = box.emplace<ui::Stack>(ui::Axis::horizontal, 8.0F);
    row.emplace<ui::Button>("Set up the inputs...").on_click(open_settings);
}

}  // namespace

/// Makes no widgets.
LiveTalk::LiveTalk(LiveDesk& desk, ui::Root& root, Host host) : desk_(desk), root_(root), host_(std::move(host)) {}

/// The Dump button is the largest one, because the person must find it at once.
void LiveTalk::build_delay(ui::Stack& body) {
    auto& top = body.emplace<ui::Stack>(ui::Axis::horizontal, 12.0F);
    top.set_align(ui::Align::center);
    delay_depth_ = &top.emplace<ui::Label>("0.0 s", ui::TextRole::display);
    delay_depth_->set_fixed_size({96, 0});
    delay_state_ = &top.emplace<ui::Label>("Off", ui::TextRole::heading);
    delay_state_->set_flex(1);
    delay_bar_ = &body.emplace<ui::ProgressBar>(0.0F);
    delay_note_ = &body.emplace<ui::Label>("", ui::TextRole::caption);
    auto& buttons = body.emplace<ui::Stack>(ui::Axis::horizontal, 8.0F);
    buttons.set_align(ui::Align::stretch);
    dump_ = &buttons.emplace<ui::Button>("DUMP", ui::ButtonKind::primary);
    dump_->set_flex(2);
    dump_->set_fixed_size({0, 48});
    dump_->on_click([this] { dump(); });
    build_ = &buttons.emplace<ui::Button>("Build");
    build_->set_flex(1);
    build_->set_tooltip("Build the delay slowly, while the show continues");
    build_->on_click([this] { desk_.start_delay(host_.now_ms()); });
    exit_ = &buttons.emplace<ui::Button>("Exit");
    exit_->set_flex(1);
    exit_->set_tooltip("Go back to no delay slowly");
    exit_->on_click([this] { desk_.leave_delay(host_.now_ms()); });
}

/// rebuild() adds the channels.
void LiveTalk::build_mixer(ui::Stack& body) {
    strips_box_ = &body;
}

/// rebuild() adds the guests.
void LiveTalk::build_guests(ui::Stack& body) {
    guests_box_ = &body;
}

/// The settings have the names and the kinds, so the panels can show inputs that are not connected.
void LiveTalk::rebuild() {
    strips_.clear();
    guests_.clear();
    strips_box_->clear_children();
    guests_box_->clear_children();
    if (desk_.size() == 0) {
        fill_empty(*strips_box_,
                   "The talk mixer has no channels. Select a microphone for the host first, then the inputs for the "
                   "guests and the telephone lines.",
                   host_.open_settings);
    } else {
        auto& row = strips_box_->emplace<ui::Stack>(ui::Axis::horizontal, 10.0F);
        row.set_align(ui::Align::stretch);
        for (usize i = 0; i < desk_.size(); ++i) {
            add_strip(row, i);
            if (desk_.guest(i) != nullptr) {
                add_guest_row(i);
            }
        }
    }
    if (guests_.empty()) {
        fill_empty(*guests_box_,
                   "There are no inputs for guests or telephone lines. A guest uses an input of a sound card now. "
                   "Invite links and telephone calls need the station server, and come later.",
                   host_.open_settings);
    }
    update();
}

/// The name and the source are above the fader, and the buttons are below it.
void LiveTalk::add_strip(ui::Stack& row, usize input) {
    const TalkInput& settings = desk_.settings().inputs[input];
    auto& column = row.emplace<ui::Stack>(ui::Axis::vertical, 8.0F);
    column.set_align(ui::Align::stretch).set_flex(1);
    column.emplace<ui::Label>(settings.name, ui::TextRole::heading, ui::TextAlign::center);
    Strip strip;
    strip.source = &column.emplace<ui::Label>("", ui::TextRole::small, ui::TextAlign::center);
    auto& level = column.emplace<ui::Stack>(ui::Axis::horizontal, 8.0F);
    level.set_justify(ui::Justify::center);
    auto& fader = level.emplace<ui::Fader>(ui::FaderKind::channel, settings.fader, 120.0F);
    fader.set_default(0.75F);
    fader.set_accessible_name("Level of " + settings.name);
    fader.on_change([this, input](f32 place) {
        desk_.set_fader(input, place);
        host_.changed(desk_.settings());
    });
    strip.meter = &level.emplace<ui::LevelMeter>(1, 120.0F);
    strip.on = &column.emplace<ui::ToggleButton>("Off");
    strip.on->set_accessible_name(settings.name + " on air");
    strip.on->on_change([this, input](bool on) { host_.report(desk_.set_on(input, on, host_.now_ms())); });
    strip.listen = &column.emplace<ui::ToggleButton>("Listen");
    strip.listen->set_accessible_name("Listen to " + settings.name);
    strip.listen->set_tooltip("Hear this channel in the headphones before it is on air");
    strip.listen->on_change([this, input](bool listen) { desk_.set_listen(input, listen); });
    strips_.push_back(strip);
}

/// One row for the person, and one row for the note.
void LiveTalk::add_guest_row(usize input) {
    GuestRow row;
    row.input = input;
    auto& column = guests_box_->emplace<ui::Stack>(ui::Axis::vertical, 4.0F);
    column.set_align(ui::Align::stretch);
    auto& top = column.emplace<ui::Stack>(ui::Axis::horizontal, 8.0F);
    top.set_align(ui::Align::center);
    row.name = &top.emplace<ui::Label>("", ui::TextRole::body);
    row.name->set_flex(1);
    row.state = &top.emplace<ui::Label>("", ui::TextRole::value, ui::TextAlign::right);
    row.state->set_fixed_size({130, 0});
    auto& bottom = column.emplace<ui::Stack>(ui::Axis::horizontal, 6.0F);
    bottom.set_align(ui::Align::center);
    row.note = &bottom.emplace<ui::Label>("", ui::TextRole::caption);
    row.note->set_flex(1);
    row.action = &bottom.emplace<ui::Button>("Ready");
    row.action->on_click([this, input] { act_on_guest(input); });
    bottom.emplace<ui::Button>("Edit...").on_click([this, input] { edit_guest(input); });
    auto& next = bottom.emplace<ui::Button>("Next guest");
    next.set_tooltip("This guest is finished. The next person on this input starts as a new guest");
    next.on_click([this, input] { host_.report(desk_.next_guest(input, host_.now_ms())); });
    guests_.push_back(row);
}

/// The desk has the rules, for example that a caller needs the delay.
void LiveTalk::act_on_guest(usize input) {
    const broadcast::Guest* guest = desk_.guest(input);
    if (guest == nullptr) {
        return;
    }
    const s64 now = host_.now_ms();
    switch (guest->state) {
        case GuestState::invited: host_.tell(guest->line + " is not connected."); break;
        case GuestState::waiting: host_.report(desk_.set_ready(input, now)); break;
        case GuestState::ready: host_.report(desk_.set_on(input, true, now)); break;
        case GuestState::on_air: host_.report(desk_.set_on(input, false, now)); break;
    }
}

/// The desk refuses a change while the guest is on air, and the dialog shows the reason.
void LiveTalk::edit_guest(usize input) {
    const broadcast::Guest* guest = desk_.guest(input);
    if (guest == nullptr) {
        return;
    }
    auto dialog = std::make_unique<dc::app::FormDialog>(guest->line);
    ui::TextField* name = &dialog->form().add_text("Name", guest->name, "The name of the person");
    ui::TextField* note = &dialog->form().add_text("Note", guest->note, "For example the subject");
    dialog->on_save([this, input, name, note]() -> std::string {
        const auto changed = desk_.describe_guest(input, name->text(), note->text(), host_.now_ms());
        return changed.ok() ? std::string() : changed.error().message;
    });
    ui::Dialog::show(root_.context(), std::move(dialog));
}

/// The buttons that do nothing now are not enabled.
void LiveTalk::update_delay(s64 now_ms) {
    const broadcast::DelayControl& delay = desk_.delay();
    const DelayState state = delay.state(now_ms);
    const s64 depth = delay.depth_ms(now_ms);
    const s64 target = delay.settings().target_ms;
    const std::string percent = std::to_string(desk_.settings().stretch_percent) + "%";
    show_text(*delay_depth_, tenths(depth));
    show_text(*delay_state_, delay_text(state, delay.safe(now_ms)));
    delay_bar_->set_progress(static_cast<f32>(depth) / static_cast<f32>(target));
    delay_bar_->set_done(delay.safe(now_ms));
    std::string note = "Target " + std::to_string(target / 1000) + " s";
    if (state == DelayState::building) {
        note += ". The show plays " + percent + " slower.";
    } else if (state == DelayState::leaving) {
        note += ". The show plays " + percent + " faster.";
    }
    show_text(*delay_note_, std::move(note));
    show_text(*dump_, "DUMP " + std::to_string(delay.settings().dump_ms / 1000) + " s");
    dump_->set_enabled(depth > 0);
    build_->set_enabled(state == DelayState::off || state == DelayState::leaving);
    exit_->set_enabled(state == DelayState::building || state == DelayState::full);
}

/// The time counts from the last change of the state.
void LiveTalk::update_guest(const GuestRow& row, s64 now_ms) {
    const broadcast::Guest* guest = desk_.guest(row.input);
    if (guest == nullptr) {
        return;
    }
    show_text(*row.name, guest->name.empty() ? guest->line : guest->name + "  (" + guest->line + ")");
    std::string state = guest_text(*guest);
    if (guest->state != GuestState::invited) {
        state += "  " + format_duration(std::max<s64>(0, now_ms - guest->since_ms));
    }
    show_text(*row.state, std::move(state));
    const std::string& problem = desk_.problem(row.input);
    show_text(*row.note, problem.empty() ? guest->note : problem);
    show_text(*row.action, action_text(guest->state));
    row.action->set_enabled(guest->state != GuestState::invited);
}

/// A guest on air with a lost connection still shows as on air, because the guest can come back.
void LiveTalk::update() {
    const s64 now = host_.now_ms();
    update_delay(now);
    for (usize i = 0; i < strips_.size(); ++i) {
        Strip& strip = strips_[i];
        const broadcast::Guest* guest = desk_.guest(i);
        const bool on = desk_.on(i) || (guest != nullptr && guest->state == GuestState::on_air);
        strip.on->set_on(on);
        show_text(*strip.on, on ? "ON AIR" : "Off");
        strip.on->set_enabled(on || desk_.connected(i));
        strip.listen->set_on(desk_.bus().channel(i).listen());
        strip.meter->set_peak(0, std::max(desk_.bus().channel(i).level(0), desk_.bus().channel(i).level(1)));
        const TalkInput& input = desk_.settings().inputs[i];
        std::string source = input.device_name.empty() ? "Default input" : input.device_name;
        if (!desk_.connected(i)) {
            source = "Not connected";
        } else if (guest != nullptr && !guest->name.empty()) {
            source = guest->name;
        }
        show_text(*strip.source, std::move(source));
    }
    for (const GuestRow& row : guests_) {
        update_guest(row, now);
    }
}

/// The first host is the presenter.
void LiveTalk::toggle_mic() {
    const auto& inputs = desk_.settings().inputs;
    const auto host = std::ranges::find(inputs, TalkKind::host, &TalkInput::kind);
    if (host == inputs.end()) {
        host_.tell("The talk mixer has no host microphone. Add one in the settings.");
        return;
    }
    const auto input = static_cast<usize>(host - inputs.begin());
    host_.report(desk_.set_on(input, !desk_.on(input), host_.now_ms()));
}

/// Tells the person how much went away.
void LiveTalk::dump() {
    const auto removed = desk_.dump(host_.now_ms());
    if (removed.ok()) {
        host_.tell("Dump: the last " + tenths(removed.value()) + " do not go on air.");
    } else {
        host_.report(removed.error());
    }
}

}  // namespace dc::air::app
