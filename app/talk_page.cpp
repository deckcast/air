// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "talk_page.hpp"

#include <deckcast/audio/input.hpp>
#include <deckcast/audio/output.hpp>
#include <deckcast/dsp/gain.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <utility>

namespace dc::air::app {

namespace {

/// Gives the names for a list: the default device, the devices, and the saved device when it is not there now.
std::vector<std::string> device_names(const std::vector<audio::DeviceInfo>& devices, const std::string& saved_id,
                                      const std::string& saved_name) {
    std::vector<std::string> names{"Default of the system"};
    for (const audio::DeviceInfo& device : devices) {
        names.push_back(device.name);
    }
    if (!saved_id.empty() && std::ranges::find(devices, saved_id, &audio::DeviceInfo::id) == devices.end()) {
        names.push_back(saved_name + " (not connected)");
    }
    return names;
}

/// Gives the place of the saved device in device_names().
usize device_index(const std::vector<audio::DeviceInfo>& devices, const std::string& saved_id) {
    if (saved_id.empty()) {
        return 0;
    }
    const auto found = std::ranges::find(devices, saved_id, &audio::DeviceInfo::id);
    return static_cast<usize>(found - devices.begin()) + 1;
}

/// Writes the selected device to the settings. The saved device after the list stays as it is.
void read_device(const std::vector<audio::DeviceInfo>& devices, usize selected, std::string& id, std::string& name) {
    if (selected == 0) {
        id.clear();
        name.clear();
    } else if (selected <= devices.size()) {
        id = devices[selected - 1].id;
        name = devices[selected - 1].name;
    }
}

/// Reads a whole number, or gives no value.
std::optional<int> parse_number(const std::string& text) {
    int value = 0;
    const char* const end = text.data() + text.size();
    const auto [rest, error] = std::from_chars(text.data(), end, value);
    return error == std::errc{} && rest == end ? std::optional(value) : std::nullopt;
}

/// Reads a whole number between two limits. A wrong text writes the problem, when there is none yet.
/// @return The number, or the lowest number when the text is wrong.
int read_number(const ui::TextField& field, const char* name, int lowest, int highest, std::string& problem) {
    const auto value = parse_number(field.text());
    if (value && *value >= lowest && *value <= highest) {
        return *value;
    }
    if (problem.empty()) {
        problem = std::string(name) + " must be a whole number from " + std::to_string(lowest) + " to " +
                  std::to_string(highest) + ".";
    }
    return lowest;
}

}  // namespace

/// An error gives an empty list, and the person still sees the default device.
TalkDevices talk_devices() {
    TalkDevices devices;
    if (auto inputs = audio::list_capture_devices(); inputs.ok()) {
        devices.inputs = std::move(inputs).value();
    }
    if (auto outputs = audio::list_playback_devices(); outputs.ok()) {
        devices.outputs = std::move(outputs).value();
    }
    return devices;
}

/// Keeps a copy, so that Cancel changes nothing.
TalkPage::TalkPage(TalkSettings settings, TalkDevices devices, Accept accept, Save save)
    : SettingsPage(kName),
      settings_(std::move(settings)),
      devices_(std::move(devices)),
      accept_(std::move(accept)),
      save_(std::move(save)) {}

/// The delay comes first, because it is the same for all the inputs.
void TalkPage::build(dc::app::Form& form) {
    form.add_heading("Broadcast delay");
    form.add_note(
        "The program goes on air some seconds late, so that you can remove bad words with Dump. A new length starts "
        "when the delay is off.");
    delay_ = &form.add_text("Length (seconds)", std::to_string(settings_.delay_ms / 1000), "1 to 60");
    dump_ =
        &form.add_text("Dump (seconds)", std::to_string(settings_.dump_ms / 1000), "The time that one dump removes");
    stretch_ = &form.add_text("Stretch (percent)", std::to_string(settings_.stretch_percent),
                              "1 to 25. A larger value builds the delay faster");
    callers_need_delay_ =
        &form.add_check("Put callers on air only when a dump can remove its full time", settings_.callers_need_delay);
    form.add_heading("Music and headphones");
    talk_over_ = &form.add_text("Music under talk (dB)",
                                std::to_string(std::lround(dsp::gain_to_db(settings_.talk_over_gain))), "-60 to 0");
    headphones_ = &form.add_check("Send the show without the delay to the headphones", settings_.headphones);
    headphones_device_ = &form.add_choice(
        "Headphones", device_names(devices_.outputs, settings_.headphones_device_id, settings_.headphones_device_name),
        device_index(devices_.outputs, settings_.headphones_device_id));
    for (usize i = 0; i < inputs_.size(); ++i) {
        build_input(form, i);
    }
}

/// An input that is not in the settings shows as Off.
void TalkPage::build_input(dc::app::Form& form, usize index) {
    InputFields& f = inputs_[index];
    const bool used = index < settings_.inputs.size();
    f.start = used ? settings_.inputs[index] : TalkInput{};
    form.add_heading("Talk channel " + std::to_string(index + 1));
    f.kind = &form.add_choice("Use", {"Off", "Host microphone", "Guest", "Telephone line"},
                              used ? static_cast<usize>(f.start.kind) + 1 : 0);
    f.name = &form.add_text("Name", f.start.name, "For example Host or Line 1");
    f.device = &form.add_choice("Device", device_names(devices_.inputs, f.start.device_id, f.start.device_name),
                                device_index(devices_.inputs, f.start.device_id));
    f.channel = &form.add_text("Device channel", std::to_string(f.start.first_channel + 1), "1 is the first input");
    f.stereo = &form.add_check("Stereo: use this channel and the next one", f.start.stereo);
    f.voice = &form.add_check("Make the voice clear and even", f.start.voice);
}

/// Channels that are Off go away, and the others keep their order.
TalkSettings TalkPage::read(std::string& problem) const {
    TalkSettings s = settings_;
    s.delay_ms = s64{1000} * read_number(*delay_, "The length of the delay", 1, 60, problem);
    s.dump_ms = s64{1000} * read_number(*dump_, "The dump", 1, 60, problem);
    s.stretch_percent = static_cast<u32>(read_number(*stretch_, "The stretch", 1, 25, problem));
    s.callers_need_delay = callers_need_delay_->checked();
    s.talk_over_gain =
        dsp::db_to_gain(static_cast<f32>(read_number(*talk_over_, "The music under talk", -60, 0, problem)));
    s.headphones = headphones_->checked();
    read_device(devices_.outputs, headphones_device_->selected(), s.headphones_device_id, s.headphones_device_name);
    s.inputs.clear();
    for (const InputFields& f : inputs_) {
        if (f.kind->selected() == 0) {
            continue;
        }
        TalkInput input = f.start;
        input.kind = static_cast<TalkKind>(f.kind->selected() - 1);
        input.name = f.name->text();
        read_device(devices_.inputs, f.device->selected(), input.device_id, input.device_name);
        input.first_channel = static_cast<u32>(read_number(*f.channel, "The device channel", 1, 64, problem)) - 1;
        input.stereo = f.stereo->checked();
        input.voice = f.voice->checked();
        s.inputs.push_back(std::move(input));
    }
    return s;
}

/// The program refuses new inputs while a channel is on air.
std::string TalkPage::check() const {
    std::string problem;
    const TalkSettings s = read(problem);
    return problem.empty() ? accept_(s) : problem;
}

/// The check already read the numbers.
void TalkPage::save() {
    std::string problem;
    save_(read(problem));
}

}  // namespace dc::air::app
