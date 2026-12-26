// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The live desk: the control part of the Live talk view. It opens the microphones and the headphones, runs the
/// broadcast delay, and decides which guest can go on air.

#include <deckcast/air/talk_bus.hpp>
#include <deckcast/air/talk_settings.hpp>
#include <deckcast/audio/input.hpp>
#include <deckcast/audio/input_buffer.hpp>
#include <deckcast/audio/output.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>
#include <deckcast/broadcast/delay.hpp>
#include <deckcast/broadcast/guests.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace dc::air {

/// The audio format of a live desk. It is the same as that of the studio.
struct LiveDeskConfig {
    u32 sample_rate{48000};                             ///< The sample rate.
    u16 channels{2};                                    ///< The channel count of the program.
    audio::Backend backend{audio::Backend::automatic};  ///< The audio API of the inputs. The tests use null.
};

/// The live desk. Call all functions on one control thread (the UI thread), except output(), which the audio output
/// uses on the audio thread. The caller supplies the time, in ms, UTC.
class LiveDesk {
public:
    /// Makes the desk over a program source, which must exist as long as the desk. It opens no device.
    LiveDesk(const LiveDeskConfig& config, audio::AudioSource& program);

    /// Closes the devices.
    ~LiveDesk();

    LiveDesk(const LiveDesk&) = delete;
    LiveDesk& operator=(const LiveDesk&) = delete;

    /// Gives the program with the talk channels, after the broadcast delay.
    [[nodiscard]] audio::AudioSource& output() noexcept { return bus_; }

    /// Gives the talk bus, for the meters.
    [[nodiscard]] const TalkBus& bus() const noexcept { return bus_; }

    /// Tells if apply() accepts new settings now.
    /// @return ErrorCode::conflict when the inputs change while a channel is on air.
    [[nodiscard]] Result<void> can_apply(const TalkSettings& settings) const;

    /// Uses new settings. A change of the inputs or the headphones closes the devices; call connect() after it.
    /// A new length of the delay starts when the delay is off.
    /// @return The result of can_apply().
    [[nodiscard]] Result<void> apply(const TalkSettings& settings, s64 now_ms);

    /// Gives the settings.
    [[nodiscard]] const TalkSettings& settings() const noexcept { return settings_; }

    /// Opens the devices that are not open: the inputs and the headphones. An input that does not open has a
    /// problem(). A device can make the system ask for a permission.
    /// @return The first problem.
    [[nodiscard]] Result<void> connect();

    /// Gives the number of inputs.
    [[nodiscard]] usize size() const noexcept { return lines_.size(); }

    /// Tells if the device of an input is open and sends audio.
    [[nodiscard]] bool connected(usize input) const noexcept;

    /// Gives the reason why an input is not connected, or an empty text.
    [[nodiscard]] const std::string& problem(usize input) const { return lines_.at(input)->problem; }

    /// Puts an input on air, or takes it off air. A guest must be ready, and a caller also needs a safe delay.
    [[nodiscard]] Result<void> set_on(usize input, bool on, s64 now_ms);

    /// Tells if an input is on air.
    [[nodiscard]] bool on(usize input) const noexcept { return bus_.channel(input).on(); }

    /// Tells if a microphone of the station is on air.
    [[nodiscard]] bool mic_live() const noexcept;

    /// Lets the presenter hear an input in the headphones while it is off air.
    void set_listen(usize input, bool listen) noexcept { bus_.channel(input).set_listen(listen); }

    /// Moves a fader.
    /// @param input  The input.
    /// @param place  The place, from 0 to 1. See fader_gain().
    void set_fader(usize input, f32 place);

    /// Gives the guest of an input, or null for a host.
    [[nodiscard]] const broadcast::Guest* guest(usize input) const noexcept;

    /// Tells that a producer spoke to a guest who waits.
    [[nodiscard]] Result<void> set_ready(usize input, s64 now_ms);

    /// Sets the name and the note of the guest of an input. The guest must not be on air.
    [[nodiscard]] Result<void> describe_guest(usize input, std::string name, std::string note, s64 now_ms);

    /// Ends the visit of a guest. The next person on the same input starts as a new guest, without a name.
    [[nodiscard]] Result<void> next_guest(usize input, s64 now_ms);

    /// Gives the broadcast delay.
    [[nodiscard]] const broadcast::DelayControl& delay() const noexcept { return delay_; }

    /// Builds the delay.
    void start_delay(s64 now_ms) noexcept { delay_.start(now_ms); }

    /// Goes back to no delay.
    void leave_delay(s64 now_ms) noexcept { delay_.leave(now_ms); }

    /// Removes the newest part of the program, which is not on air yet.
    /// @return The time that was removed, in ms. Without a delay, ErrorCode::conflict.
    [[nodiscard]] Result<s64> dump(s64 now_ms);

    /// Updates the delay and the guests. Call it 20 to 60 times each second.
    /// @return The names of the guests who went off air because their connection was down for too long.
    std::vector<std::string> advance(s64 now_ms);

    /// Gives the place where the audio of an input goes. The tests and the demo use it without a device.
    [[nodiscard]] audio::AudioSink& sink(usize input) { return *lines_.at(input)->buffer; }

    /// Tells the desk that an input without a device sends audio. For the tests and the demo.
    void simulate_connection(usize input, bool connected) { lines_.at(input)->simulated = connected; }

private:
    /// Gives the audio of one capture device to its inputs, because two inputs can use one sound card.
    class Device;

    /// One input.
    struct Line {
        std::unique_ptr<audio::InputBuffer> buffer;  ///< The audio between the two devices.
        Device* device{nullptr};                     ///< The device, when it is open.
        std::optional<broadcast::GuestId> guest;     ///< The guest, when the input is not for a host.
        std::string problem;                         ///< The reason why the device is not open.
        bool simulated{false};                       ///< The test or the demo sends the audio.
    };

    /// Tells if new settings use the same devices and rules, so that the devices can stay open.
    [[nodiscard]] bool same_lines(const TalkSettings& settings) const;

    /// Closes the devices and removes the inputs from the bus.
    void close() noexcept;

    /// Opens the device of each input that has none.
    [[nodiscard]] Result<void> open_inputs();

    /// Opens the headphones when the settings have them.
    [[nodiscard]] Result<void> open_headphones();

    /// Makes the inputs of the settings.
    void make_lines(s64 now_ms);

    /// Adds a guest for an input.
    [[nodiscard]] Result<void> add_guest(usize input, std::string name, std::string note, s64 now_ms);

    /// Uses the new settings of the delay when the delay is off.
    void update_delay_settings(s64 now_ms) noexcept;

    /// Tells if a channel is on air.
    [[nodiscard]] bool any_on() const noexcept;

    LiveDeskConfig config_;
    TalkSettings settings_;
    TalkBus bus_;
    broadcast::DelayControl delay_;
    broadcast::GuestList guests_;
    std::vector<std::unique_ptr<Line>> lines_;
    std::vector<std::unique_ptr<Device>> devices_;
    std::unique_ptr<audio::AudioOutput> headphones_;
};

}  // namespace dc::air
