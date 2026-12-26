// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/talk_bus.hpp>
#include <deckcast/air/talk_settings.hpp>
#include <deckcast/dsp/gain.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace dc::air {

namespace {

constexpr std::array<std::string_view, 3> kKindNames{"host", "guest", "caller"};

}  // namespace

/// The order is that of the enum.
std::string_view name_of(TalkKind kind) noexcept {
    return kKindNames[static_cast<usize>(kind)];
}

/// Looks in the same list.
TalkKind talk_kind_from(std::string_view name) noexcept {
    for (usize i = 0; i < kKindNames.size(); ++i) {
        if (kKindNames[i] == name) {
            return static_cast<TalkKind>(i);
        }
    }
    return TalkKind::host;
}

/// Checks the inputs first, then the delay.
Result<void> check(const TalkSettings& s) {
    const auto wrong = [](std::string text) { return fail(ErrorCode::invalid_argument, std::move(text)); };
    if (s.inputs.size() > kTalkChannels) {
        return wrong("The talk mixer has " + std::to_string(kTalkChannels) + " channels.");
    }
    for (auto it = s.inputs.begin(); it != s.inputs.end(); ++it) {
        if (it->name.empty()) {
            return wrong("Type a name for each input of the talk mixer.");
        }
        if (std::any_of(s.inputs.begin(), it, [&](const TalkInput& other) { return other.name == it->name; })) {
            return wrong("Two inputs of the talk mixer have the name " + it->name + ".");
        }
    }
    if (s.delay_ms < 1'000 || s.delay_ms > kMaxDelayMs) {
        return wrong("The broadcast delay must be from 1 to " + std::to_string(kMaxDelayMs / 1'000) + " seconds.");
    }
    if (s.dump_ms < 1'000 || s.dump_ms > s.delay_ms) {
        return wrong("The dump must be from 1 second to the length of the delay.");
    }
    if (s.stretch_percent < 1 || s.stretch_percent > 25) {
        return wrong("The stretch must be from 1 to 25 percent.");
    }
    return {};
}

/// At 4 percent, 25 seconds of program build 1 second of delay.
broadcast::DelaySettings delay_settings(const TalkSettings& s) noexcept {
    broadcast::DelaySettings out;
    out.target_ms = s.delay_ms;
    out.dump_ms = s.dump_ms;
    out.build_ms = s.delay_ms * 100 / std::max<u32>(1, s.stretch_percent);
    out.leave_ms = out.build_ms;
    return out;
}

/// The travel above 0.75 is 40 dB for each full length. Below it, the scale becomes steeper to -60 dB at the bottom.
f32 fader_gain(f32 place) noexcept {
    const f32 p = std::clamp(place, 0.0F, 1.0F);
    if (p <= 0.0F) {
        return 0.0F;
    }
    constexpr f32 unity = 0.75F;
    if (p >= unity) {
        return dsp::db_to_gain((p - unity) * 40.0F);
    }
    const f32 down = (unity - p) / unity;
    return dsp::db_to_gain(-60.0F * down * std::sqrt(down));
}

}  // namespace dc::air
