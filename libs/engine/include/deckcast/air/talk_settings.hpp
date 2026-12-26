// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The settings of the Live talk view: the inputs of the talk mixer, the broadcast delay and the headphones.

#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>
#include <deckcast/broadcast/delay.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace dc::air {

/// Who speaks into an input.
enum class TalkKind : u8 {
    host,    ///< A microphone of the station. The button puts it on air at once.
    guest,   ///< An invited guest, for example in a second studio or on a remote link.
    caller,  ///< A telephone line. It needs the broadcast delay.
};

/// Gives the name of a kind in the settings file.
[[nodiscard]] std::string_view name_of(TalkKind kind) noexcept;

/// Reads the name of a kind. A name that is not known gives host.
[[nodiscard]] TalkKind talk_kind_from(std::string_view name) noexcept;

/// One input of the talk mixer.
struct TalkInput {
    TalkKind kind{TalkKind::host};  ///< Who speaks.
    std::string name;               ///< The name in the mixer, for example "Host". It is unique.
    std::string device_id;          ///< The capture device, or empty for the default device of the system.
    std::string device_name;        ///< The name of the device, for the person.
    u32 first_channel{0};           ///< The first channel of the device, from 0.
    bool stereo{false};             ///< Uses two channels of the device.
    f32 fader{0.75F};               ///< The place of the fader, from 0 to 1. 0.75 is 0 dB.
    bool voice{true};               ///< Uses the high-pass filter and the compressor for speech.

    friend bool operator==(const TalkInput&, const TalkInput&) = default;
};

/// The settings of the Live talk view.
struct TalkSettings {
    std::vector<TalkInput> inputs;       ///< The inputs, at most kTalkChannels.
    s64 delay_ms{20'000};                ///< The full broadcast delay.
    s64 dump_ms{7'000};                  ///< The time that one dump removes.
    u32 stretch_percent{4};              ///< How much slower the program plays while the delay builds.
    f32 talk_over_gain{0.25F};           ///< The gain of the music while a person speaks on air.
    bool callers_need_delay{true};       ///< A caller goes on air only when one dump can remove its full time.
    bool headphones{false};              ///< Opens a second output with the mix before the delay.
    std::string headphones_device_id;    ///< The output device, or empty for the default device.
    std::string headphones_device_name;  ///< The name of the device, for the person.

    friend bool operator==(const TalkSettings&, const TalkSettings&) = default;
};

/// The longest broadcast delay of Air. The engine keeps the memory for it.
inline constexpr s64 kMaxDelayMs = 60'000;

/// Checks the settings. Gives ErrorCode::invalid_argument with a text for the person when one is not correct.
[[nodiscard]] Result<void> check(const TalkSettings& settings);

/// Gives the settings of the delay control: the time to build comes from the stretch.
[[nodiscard]] broadcast::DelaySettings delay_settings(const TalkSettings& settings) noexcept;

/// Gives the gain of a fader. 0.75 is 0 dB, 1 is +10 dB, and 0 is silence.
[[nodiscard]] f32 fader_gain(f32 place) noexcept;

}  // namespace dc::air
