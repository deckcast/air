// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/program_bus.hpp>

#include <algorithm>
#include <cmath>

namespace dc::air {

/// Allocates the work buffers and sets all faders to 1. No deck is live until a command makes it live.
ProgramBus::ProgramBus(std::array<audio::AudioSource*, kDeckCount> sources, u32 sample_rate, u16 channels,
                       usize max_block_frames)
    : sources_(sources),
      channels_(std::max<u16>(1, channels)),
      max_block_frames_(std::max<usize>(16, max_block_frames)),
      scratch_(kDeckCount * max_block_frames_ * channels_, 0.0F),
      program_meter_(sample_rate),
      meters_{dsp::PeakMeter(sample_rate), dsp::PeakMeter(sample_rate), dsp::PeakMeter(sample_rate)} {
    for (usize i = 0; i < kDeckCount; ++i) {
        fader_target_[i].store(1.0F, std::memory_order_relaxed);
        fader_[i] = 1.0F;
        steady_[i] = 0.0F;
    }
    steady_[index_of(DeckId::aux)] = 1.0F;
}

/// Stores the target. The audio thread ramps to it.
void ProgramBus::set_fader(DeckId deck, f32 gain) noexcept {
    fader_target_[index_of(deck)].store(std::max(0.0F, gain), std::memory_order_relaxed);
}

/// Sends a fade command to the audio thread.
bool ProgramBus::start_fade(DeckId from, DeckId to, CrossfadeMode mode, s64 frames) noexcept {
    fading_out_.store(frames > 0 && mode != CrossfadeMode::cut, std::memory_order_release);
    return commands_.push(Command{Command::Type::fade, from, to, mode, false, std::max<s64>(0, frames)});
}

/// Sends a live command to the audio thread.
bool ProgramBus::set_live(DeckId deck, bool live) noexcept {
    return commands_.push(Command{Command::Type::live, deck, deck, CrossfadeMode::cut, live, 0});
}

/// Reads the meter of the deck.
f32 ProgramBus::level(DeckId deck, usize channel) const noexcept {
    return meters_[index_of(deck)].level(channel);
}

/// Reads the meter of the program.
f32 ProgramBus::program_level(usize channel) const noexcept {
    return program_meter_.level(channel);
}

/// A new fade ends the old one: the old fade jumps to its end gains first.
void ProgramBus::take_commands() noexcept {
    Command c{};
    while (commands_.pop(c)) {
        if (c.type == Command::Type::live) {
            steady_[index_of(c.from)] = c.live ? 1.0F : 0.0F;
            continue;
        }
        if (fade_active_) {
            steady_[fade_from_] = 0.0F;
            steady_[fade_to_] = 1.0F;
        }
        fade_from_ = index_of(c.from);
        fade_to_ = index_of(c.to);
        fade_mode_ = c.mode;
        fade_frames_ = c.frames;
        fade_pos_ = 0;
        fade_active_ = c.frames > 0 && c.mode != CrossfadeMode::cut;
        if (!fade_active_) {
            steady_[fade_from_] = 0.0F;
            steady_[fade_to_] = 1.0F;
            fading_out_.store(false, std::memory_order_release);
        }
    }
}

/// Gives the gain of the deck in the fade, or its steady gain when the deck is not in the fade.
f32 ProgramBus::fade_gain_at(usize deck, s64 offset) const noexcept {
    if (!fade_active_ || (deck != fade_from_ && deck != fade_to_)) {
        return steady_[deck];
    }
    const f32 t = static_cast<f32>(std::min(fade_pos_ + offset, fade_frames_)) / static_cast<f32>(fade_frames_);
    const auto [out_gain, in_gain] = transition_gains(fade_mode_, t);
    return deck == fade_from_ ? out_gain : in_gain;
}

/// Renders in parts of at most max_block_frames. Output with another channel count than the bus is silent.
void ProgramBus::render(std::span<f32> interleaved, usize channels) noexcept {
    if (channels != channels_) {
        std::fill(interleaved.begin(), interleaved.end(), 0.0F);
        return;
    }
    take_commands();
    const usize block = max_block_frames_ * channels_;
    for (usize done = 0; done < interleaved.size(); done += block) {
        const usize count = std::min(block, interleaved.size() - done);
        render_block(interleaved.subspan(done, count), channels);
    }
}

/// Renders each deck into its buffer, meters it, and adds it to the output with a linear ramp of the
/// gain from the start to the end of the block.
void ProgramBus::render_block(std::span<f32> out, usize channels) noexcept {
    const usize frames = out.size() / channels;
    const usize stride = max_block_frames_ * channels_;
    const f32 duck_target =
        aux_active_.load(std::memory_order_relaxed) ? duck_target_.load(std::memory_order_relaxed) : 1.0F;
    std::fill(out.begin(), out.end(), 0.0F);
    for (usize d = 0; d < kDeckCount; ++d) {
        std::span<f32> buf(scratch_.data() + d * stride, out.size());
        if (sources_[d] == nullptr) {
            continue;
        }
        sources_[d]->render(buf, channels);
        const f32 fader_end = fader_target_[d].load(std::memory_order_relaxed);
        const bool program_deck = d != index_of(DeckId::aux);
        const f32 duck_start = program_deck ? duck_ : 1.0F;
        const f32 duck_end = program_deck ? duck_target : 1.0F;
        const f32 g0 = fader_[d] * fade_gain_at(d, 0) * duck_start;
        const f32 g1 = fader_end * fade_gain_at(d, static_cast<s64>(frames)) * duck_end;
        fader_[d] = fader_end;
        const f32 step = (g1 - g0) / static_cast<f32>(frames);
        f32 g = g0;
        for (usize f = 0; f < frames; ++f) {
            const usize base = f * channels;
            for (usize c = 0; c < channels; ++c) {
                buf[base + c] *= g;
                out[base + c] += buf[base + c];
            }
            g += step;
        }
        meters_[d].process(buf, channels);
    }
    duck_ = duck_target;
    if (fade_active_) {
        fade_pos_ += static_cast<s64>(frames);
        if (fade_pos_ >= fade_frames_) {
            fade_active_ = false;
            steady_[fade_from_] = 0.0F;
            steady_[fade_to_] = 1.0F;
            fading_out_.store(false, std::memory_order_release);
        }
    }
    program_meter_.process(out, channels);
    frames_.fetch_add(frames, std::memory_order_relaxed);
}

}  // namespace dc::air
