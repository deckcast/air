// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/crossfade.hpp>
#include <deckcast/dsp/fade.hpp>

#include <algorithm>

namespace dc::air {

/// Maps the mode to a core fade curve. The cut mode has no overlap: the incoming deck is at full level.
std::pair<f32, f32> transition_gains(CrossfadeMode mode, f32 t) noexcept {
    switch (mode) {
        case CrossfadeMode::cut: return {0.0F, 1.0F};
        case CrossfadeMode::linear: return dsp::crossfade_gains(dsp::FadeCurve::linear, t);
        case CrossfadeMode::smooth: return dsp::crossfade_gains(dsp::FadeCurve::equal_power, t);
    }
    return {0.0F, 1.0F};
}

/// Uses the outro marker when it is set and permitted. Otherwise the overlap ends at the end of play.
s64 transition_start_ms(const Track& outgoing, const CrossfadeSettings& settings) noexcept {
    const s64 end = outgoing.end_ms();
    s64 start = end;
    if (settings.use_outro_markers && outgoing.outro_ms > 0 && outgoing.outro_ms < end) {
        start = outgoing.outro_ms;
    } else if (settings.mode != CrossfadeMode::cut) {
        start = end - std::max<s64>(0, settings.duration_ms);
    }
    return std::clamp(start, outgoing.cue_in_ms, std::max(outgoing.cue_in_ms, end));
}

/// The overlap is the shorter of the setting and the time from the start point to the end of play.
s64 transition_length_ms(const Track& outgoing, const CrossfadeSettings& settings) noexcept {
    if (settings.mode == CrossfadeMode::cut) {
        return 0;
    }
    const s64 left = outgoing.end_ms() - transition_start_ms(outgoing, settings);
    return std::clamp<s64>(settings.duration_ms, 0, std::max<s64>(0, left));
}

/// Gives the name that the window shows.
std::string_view to_string(CrossfadeMode mode) noexcept {
    switch (mode) {
        case CrossfadeMode::cut: return "Cut";
        case CrossfadeMode::linear: return "Linear";
        case CrossfadeMode::smooth: return "Smooth";
    }
    return "Smooth";
}

}  // namespace dc::air
