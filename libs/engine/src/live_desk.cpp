// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/live_desk.hpp>

#include <algorithm>
#include <utility>

namespace dc::air {

/// The list of the inputs does not change while the device is open.
class LiveDesk::Device final : public audio::AudioSink {
public:
    /// Keeps the id and the inputs.
    Device(std::string id, std::vector<audio::AudioSink*> inputs) : id_(std::move(id)), inputs_(std::move(inputs)) {}

    /// Opens and starts the device with all its channels.
    Result<void> open(const LiveDeskConfig& config) {
        audio::InputConfig input;
        input.backend = config.backend;
        input.device_id = id_;
        input.sample_rate = config.sample_rate;
        input.channels = 0;
        auto opened = audio::AudioInput::open(input, *this);
        if (!opened.ok()) {
            return opened.error();
        }
        input_ = std::move(opened).value();
        return input_->start();
    }

    /// Tells if the device runs.
    [[nodiscard]] bool running() const noexcept { return input_ != nullptr && input_->running(); }

    /// Gives the audio to each input. Each input takes its own channels.
    void capture(std::span<const f32> interleaved, usize channels) noexcept override {
        for (audio::AudioSink* input : inputs_) {
            input->capture(interleaved, channels);
        }
    }

private:
    std::string id_;
    std::vector<audio::AudioSink*> inputs_;
    std::unique_ptr<audio::AudioInput> input_;  // The last member, so that it closes first.
};

/// The bus keeps the memory for the longest delay, so that a new length needs no new bus.
LiveDesk::LiveDesk(const LiveDeskConfig& config, audio::AudioSource& program)
    : config_(config),
      bus_(program, config.sample_rate, config.channels, static_cast<usize>(kMaxDelayMs) * config.sample_rate / 1000),
      delay_(delay_settings(settings_)) {
    bus_.set_talk_over_gain(settings_.talk_over_gain);
}

/// Closes the devices before the bus goes away.
LiveDesk::~LiveDesk() {
    close();
}

/// The fader is not a reason to open the devices again.
bool LiveDesk::same_lines(const TalkSettings& settings) const {
    const auto same = [](TalkInput a, const TalkInput& b) {
        a.fader = b.fader;
        return a == b;
    };
    return std::equal(settings.inputs.begin(), settings.inputs.end(), settings_.inputs.begin(), settings_.inputs.end(),
                      same) &&
           settings.headphones == settings_.headphones &&
           settings.headphones_device_id == settings_.headphones_device_id &&
           settings.callers_need_delay == settings_.callers_need_delay;
}

/// A new input would close the devices of the channels on air.
Result<void> LiveDesk::can_apply(const TalkSettings& settings) const {
    if (auto checked = check(settings); !checked.ok()) {
        return checked;
    }
    if (any_on() && !same_lines(settings)) {
        return fail(ErrorCode::conflict, "Take all the channels off air before you change the inputs.");
    }
    return {};
}

/// The channels keep their inputs when only the faders, the delay or the talk-over gain change.
Result<void> LiveDesk::apply(const TalkSettings& settings, s64 now_ms) {
    if (auto possible = can_apply(settings); !possible.ok()) {
        return possible;
    }
    const bool keep = same_lines(settings);
    settings_ = settings;
    bus_.set_talk_over_gain(settings_.talk_over_gain);
    update_delay_settings(now_ms);
    if (!keep) {
        close();
        make_lines(now_ms);
    }
    for (usize i = 0; i < lines_.size(); ++i) {
        set_fader(i, settings_.inputs[i].fader);
    }
    return {};
}

/// Opens the inputs also when the headphones have a problem.
Result<void> LiveDesk::connect() {
    Result<void> inputs = open_inputs();
    Result<void> headphones = open_headphones();
    return inputs.ok() ? headphones : inputs;
}

/// A device that stopped, for example because the person removed it, opens again.
Result<void> LiveDesk::open_inputs() {
    Result<void> first;
    for (usize i = 0; i < lines_.size(); ++i) {
        if (lines_[i]->device != nullptr && lines_[i]->device->running()) {
            continue;
        }
        const std::string& id = settings_.inputs[i].device_id;
        std::vector<Line*> users;
        std::vector<audio::AudioSink*> sinks;
        for (usize k = 0; k < lines_.size(); ++k) {
            if (settings_.inputs[k].device_id == id) {
                users.push_back(lines_[k].get());
                sinks.push_back(lines_[k]->buffer.get());
            }
        }
        std::erase_if(devices_, [&](const auto& device) { return device.get() == lines_[i]->device; });
        auto device = std::make_unique<Device>(id, std::move(sinks));
        const Result<void> opened = device->open(config_);
        for (Line* line : users) {
            line->device = opened.ok() ? device.get() : nullptr;
            line->problem = opened.ok() ? std::string() : opened.error().message;
        }
        if (opened.ok()) {
            devices_.push_back(std::move(device));
        } else if (first.ok()) {
            first = opened;
        }
    }
    return first;
}

/// Small buffers, because the presenter hears the show with this delay.
Result<void> LiveDesk::open_headphones() {
    if (!settings_.headphones || (headphones_ != nullptr && headphones_->running())) {
        return {};
    }
    headphones_.reset();
    audio::OutputConfig output;
    output.backend = config_.backend;
    output.device_id = settings_.headphones_device_id;
    output.sample_rate = config_.sample_rate;
    output.channels = config_.channels;
    auto opened = audio::AudioOutput::open(output, bus_.headphones());
    if (!opened.ok()) {
        return fail(opened.error().code, "The headphones did not open: " + opened.error().message);
    }
    headphones_ = std::move(opened).value();
    return headphones_->start();
}

/// The devices use the buffers, and the bus uses them too, so the buffers go last.
void LiveDesk::close() noexcept {
    headphones_.reset();
    devices_.clear();
    for (usize i = 0; i < lines_.size(); ++i) {
        TalkChannel& channel = bus_.channel(i);
        channel.set_on(false);
        channel.set_listen(false);
        channel.input().remove(*lines_[i]->buffer);
    }
    lines_.clear();
}

/// An input keeps 50 ms, because the program output uses large buffers.
void LiveDesk::make_lines(s64 now_ms) {
    guests_ = broadcast::GuestList({.max_on_air = kTalkChannels, .callers_need_delay = settings_.callers_need_delay});
    for (usize i = 0; i < settings_.inputs.size(); ++i) {
        const TalkInput& input = settings_.inputs[i];
        auto line = std::make_unique<Line>();
        line->buffer = std::make_unique<audio::InputBuffer>(audio::InputBufferConfig{
            .sample_rate = config_.sample_rate,
            .first_channel = input.first_channel,
            .channels = input.stereo ? usize{2} : usize{1},
            .target_frames = config_.sample_rate / 20,
        });
        TalkChannel& channel = bus_.channel(i);
        channel.set_voice(input.voice);
        channel.set_in_headphones(input.kind != TalkKind::host);
        channel.input().add(*line->buffer);
        lines_.push_back(std::move(line));
        if (input.kind != TalkKind::host) {
            // The name of an input is unique, so this cannot fail.
            static_cast<void>(add_guest(i, {}, {}, now_ms));
        }
    }
}

/// The name of the input is the line.
Result<void> LiveDesk::add_guest(usize input, std::string name, std::string note, s64 now_ms) {
    broadcast::Guest guest;
    guest.kind =
        settings_.inputs[input].kind == TalkKind::caller ? broadcast::GuestKind::caller : broadcast::GuestKind::audio;
    guest.line = settings_.inputs[input].name;
    guest.name = std::move(name);
    guest.note = std::move(note);
    auto added = guests_.add(std::move(guest), now_ms);
    if (!added.ok()) {
        return added.error();
    }
    lines_[input]->guest = added.value();
    return connected(input) ? guests_.set_connected(added.value(), true, now_ms) : Result<void>{};
}

/// A device that the person removed does not run.
bool LiveDesk::connected(usize input) const noexcept {
    const Line& line = *lines_[input];
    return line.simulated || (line.device != nullptr && line.device->running());
}

/// The guest list has the rules for guests and callers.
Result<void> LiveDesk::set_on(usize input, bool on, s64 now_ms) {
    if (input >= lines_.size()) {
        return fail(ErrorCode::not_found, "The talk mixer does not have this input.");
    }
    const Line& line = *lines_[input];
    if (on && !connected(input)) {
        return fail(ErrorCode::conflict, settings_.inputs[input].name + " is not connected.");
    }
    if (line.guest) {
        const broadcast::GuestState wanted = on ? broadcast::GuestState::ready : broadcast::GuestState::on_air;
        if (guest(input)->state != wanted) {
            return on && !this->on(input) ? fail(ErrorCode::conflict, "Speak to " + settings_.inputs[input].name +
                                                                          " first, then press Ready.")
                                          : Result<void>{};
        }
        auto changed = on ? guests_.put_on_air(*line.guest, now_ms, delay_.safe(now_ms))
                          : guests_.take_off_air(*line.guest, now_ms);
        if (!changed.ok()) {
            return changed;
        }
    }
    bus_.channel(input).set_on(on);
    return {};
}

/// Looks at the inputs of the hosts only.
bool LiveDesk::mic_live() const noexcept {
    for (usize i = 0; i < lines_.size(); ++i) {
        if (settings_.inputs[i].kind == TalkKind::host && on(i)) {
            return true;
        }
    }
    return false;
}

/// Looks at all the inputs.
bool LiveDesk::any_on() const noexcept {
    for (usize i = 0; i < lines_.size(); ++i) {
        if (on(i)) {
            return true;
        }
    }
    return false;
}

/// Keeps the place in the settings, so that the program can save it.
void LiveDesk::set_fader(usize input, f32 place) {
    settings_.inputs.at(input).fader = std::clamp(place, 0.0F, 1.0F);
    bus_.channel(input).set_fader(fader_gain(place));
}

/// Finds the guest by the line.
const broadcast::Guest* LiveDesk::guest(usize input) const noexcept {
    return lines_[input]->guest ? guests_.find_line(settings_.inputs[input].name) : nullptr;
}

/// The guest list refuses a guest who is not connected.
Result<void> LiveDesk::set_ready(usize input, s64 now_ms) {
    if (guest(input) == nullptr) {
        return fail(ErrorCode::invalid_argument, "This input is not for a guest.");
    }
    return guests_.set_ready(*lines_[input]->guest, now_ms);
}

/// The guest list does not change a name, so the guest gets a new entry with the same state.
Result<void> LiveDesk::describe_guest(usize input, std::string name, std::string note, s64 now_ms) {
    const broadcast::Guest* present = guest(input);
    if (present == nullptr) {
        return fail(ErrorCode::invalid_argument, "This input is not for a guest.");
    }
    if (present->state == broadcast::GuestState::on_air) {
        return fail(ErrorCode::conflict, "Take the guest off air before you change the name.");
    }
    const bool ready = present->state == broadcast::GuestState::ready;
    guests_.remove(present->id);
    if (auto added = add_guest(input, std::move(name), std::move(note), now_ms); !added.ok()) {
        return added;
    }
    return ready ? set_ready(input, now_ms) : Result<void>{};
}

/// Takes the guest off air first.
Result<void> LiveDesk::next_guest(usize input, s64 now_ms) {
    if (guest(input) == nullptr) {
        return fail(ErrorCode::invalid_argument, "This input is not for a guest.");
    }
    if (auto off = set_on(input, false, now_ms); !off.ok()) {
        return off;
    }
    set_listen(input, false);
    guests_.remove(*lines_[input]->guest);
    return add_guest(input, {}, {}, now_ms);
}

/// The audio thread gets the dump and the new length in one write.
Result<s64> LiveDesk::dump(s64 now_ms) {
    auto removed = delay_.dump(now_ms);
    if (removed.ok()) {
        bus_.delay().dump(static_cast<usize>(removed.value()) * config_.sample_rate / 1000);
    }
    return removed;
}

/// A delay that is on keeps its length.
void LiveDesk::update_delay_settings(s64 now_ms) noexcept {
    const broadcast::DelaySettings wanted = delay_settings(settings_);
    const broadcast::DelaySettings& present = delay_.settings();
    const bool same = wanted.target_ms == present.target_ms && wanted.dump_ms == present.dump_ms &&
                      wanted.build_ms == present.build_ms;
    if (!same && delay_.state(now_ms) == broadcast::DelayState::off) {
        delay_ = broadcast::DelayControl(wanted);
    }
}

/// Tells the guest list about the connections, and the bus about the guests.
std::vector<std::string> LiveDesk::advance(s64 now_ms) {
    update_delay_settings(now_ms);
    bus_.delay().set_target(static_cast<usize>(delay_.depth_ms(now_ms)) * config_.sample_rate / 1000);
    for (usize i = 0; i < lines_.size(); ++i) {
        const broadcast::Guest* present = guest(i);
        if (present == nullptr) {
            if (on(i) && !connected(i)) {
                bus_.channel(i).set_on(false);
            }
        } else if (present->connected != connected(i)) {
            static_cast<void>(guests_.set_connected(present->id, connected(i), now_ms));
        }
    }
    std::vector<std::string> lost;
    const std::vector<broadcast::GuestId> gone = guests_.advance(now_ms);
    for (usize i = 0; i < lines_.size(); ++i) {
        if (const broadcast::Guest* present = guest(i); present != nullptr) {
            bus_.channel(i).set_on(present->audible());
            if (std::find(gone.begin(), gone.end(), present->id) != gone.end()) {
                lost.push_back(present->name.empty() ? present->line : present->name);
            }
        }
    }
    return lost;
}

}  // namespace dc::air
