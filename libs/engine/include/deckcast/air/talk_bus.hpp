// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The talk bus: it adds the microphones, the guests and the callers to the program, and sends the result through the
/// broadcast delay. It also makes the headphone mix, which has no delay.

#include <deckcast/audio/input_buffer.hpp>
#include <deckcast/audio/mixer.hpp>
#include <deckcast/audio/source.hpp>
#include <deckcast/base/types.hpp>
#include <deckcast/dsp/biquad.hpp>
#include <deckcast/dsp/dynamics.hpp>
#include <deckcast/dsp/gain.hpp>
#include <deckcast/dsp/meter.hpp>
#include <deckcast/dsp/stretch_delay.hpp>

#include <array>
#include <atomic>
#include <memory>
#include <span>
#include <vector>

namespace dc::air {

/// The number of channels in the talk mixer.
inline constexpr usize kTalkChannels = 6;

/// A gain that the audio thread moves to its target with no click. The ramp starts only when the target changes.
class SmoothGain {
public:
    /// Starts at a gain.
    /// @param gain    The first gain.
    /// @param frames  The length of a change.
    SmoothGain(f32 gain, usize frames) noexcept : ramp_(gain, frames), target_(gain) {}

    /// Sets the gain to move to.
    void move_to(f32 gain) noexcept {
        if (gain != target_) {
            target_ = gain;
            ramp_.set_target(gain);
        }
    }

    /// Tells if the gain is 0 and stays 0.
    [[nodiscard]] bool silent() const noexcept { return target_ == 0.0F && ramp_.settled(); }

    /// Multiplies the audio by the gain.
    void process(std::span<f32> interleaved, usize channels) noexcept { ramp_.process(interleaved, channels); }

private:
    dsp::GainRamp ramp_;
    f32 target_;
};

/// One channel of the talk mixer. The control thread changes it, and the audio thread of the TalkBus renders it.
class TalkChannel {
public:
    /// Makes a channel without an input, off air.
    TalkChannel(u32 sample_rate, usize max_block_frames, usize channels);

    /// Gives the inputs of the channel. When remove() returns, the audio thread does not use the source.
    [[nodiscard]] audio::Mixer& input() noexcept { return input_; }

    /// Puts the channel on air, or takes it off.
    void set_on(bool on) noexcept { on_.store(on, std::memory_order_relaxed); }

    /// Tells if the channel is on air.
    [[nodiscard]] bool on() const noexcept { return on_.load(std::memory_order_relaxed); }

    /// Sets the fader, as a linear gain.
    void set_fader(f32 gain) noexcept { fader_.store(gain, std::memory_order_relaxed); }

    /// Lets the presenter hear the channel in the headphones while it is off air.
    void set_listen(bool listen) noexcept { listen_.store(listen, std::memory_order_relaxed); }

    /// Tells if the presenter hears the channel while it is off air.
    [[nodiscard]] bool listen() const noexcept { return listen_.load(std::memory_order_relaxed); }

    /// Puts the channel into the headphone mix while it is on air. A host must not hear the own voice late.
    void set_in_headphones(bool in) noexcept { in_headphones_.store(in, std::memory_order_relaxed); }

    /// Turns the voice processing on or off: a high-pass filter at 80 Hz and a compressor.
    void set_voice(bool voice) noexcept { voice_.store(voice, std::memory_order_relaxed); }

    /// Gives the level of the input before the fader, as a linear gain. Any thread.
    [[nodiscard]] f32 level(usize channel) const noexcept { return meter_.level(channel); }

    /// Adds the channel to the program and to the headphone mix. Audio thread.
    /// @param program     The program mix.
    /// @param headphones  The headphone mix, of the same size.
    /// @param channels    The channel count of the two mixes.
    void add_to(std::span<f32> program, std::span<f32> headphones, usize channels) noexcept;

private:
    audio::Mixer input_;
    std::vector<f32> dry_;  ///< The audio of the input.
    std::vector<f32> wet_;  ///< The audio after the fader.
    dsp::Biquad high_pass_;
    dsp::Compressor compressor_;
    dsp::PeakMeter meter_;
    SmoothGain air_gain_;
    SmoothGain listen_gain_;
    std::atomic<bool> on_{false};
    std::atomic<bool> listen_{false};
    std::atomic<bool> in_headphones_{true};
    std::atomic<bool> voice_{false};
    std::atomic<f32> fader_{1.0F};
};

/// Mixes the talk channels over a program source. Call render() on the audio thread, and the other functions on the
/// control thread. The meters are for any thread.
///
/// The steps for each block: the program, the talk-over gain, the talk channels, a limiter at -1 dBFS, the headphone
/// output, and last the broadcast delay. So the presenter hears the show without the delay.
class TalkBus final : public audio::AudioSource {
public:
    /// Makes the bus.
    /// @param program           The music and the carts. It must exist as long as the bus.
    /// @param sample_rate       The frames in one second.
    /// @param channels          The channel count.
    /// @param max_delay_frames  The longest broadcast delay.
    /// @param max_block_frames  The size of the work memory. A larger render() call is done in parts.
    TalkBus(audio::AudioSource& program, u32 sample_rate, u16 channels, usize max_delay_frames,
            usize max_block_frames = 1024);

    /// Gives a channel. The index is less than kTalkChannels.
    [[nodiscard]] TalkChannel& channel(usize index) noexcept { return *talk_[index]; }
    /// Gives a channel. The index is less than kTalkChannels.
    [[nodiscard]] const TalkChannel& channel(usize index) const noexcept { return *talk_[index]; }

    /// Sets the gain of the program while a talk channel is on air. 1 means no change.
    void set_talk_over_gain(f32 gain) noexcept { talk_over_.store(gain, std::memory_order_relaxed); }

    /// Gives the broadcast delay.
    [[nodiscard]] dsp::StretchDelay& delay() noexcept { return delay_; }
    /// Gives the broadcast delay.
    [[nodiscard]] const dsp::StretchDelay& delay() const noexcept { return delay_; }

    /// Gives the headphone mix, for a second output device.
    [[nodiscard]] audio::AudioSource& headphones() noexcept { return headphones_; }

    /// Gives the level of the mix before the delay, as a linear gain. Any thread.
    [[nodiscard]] f32 level(usize channel) const noexcept { return meter_.level(channel); }

    /// Writes the delayed mix. Real-time safe.
    void render(std::span<f32> interleaved, usize channels) noexcept override;

private:
    /// Renders one part of at most max_block_frames frames.
    void render_block(std::span<f32> out) noexcept;

    audio::AudioSource& program_;
    usize channels_;
    usize max_block_frames_;
    std::array<std::unique_ptr<TalkChannel>, kTalkChannels> talk_;
    std::vector<f32> headphone_mix_;
    audio::InputBuffer headphones_;
    SmoothGain program_gain_;
    dsp::Limiter limiter_;
    dsp::StretchDelay delay_;
    dsp::PeakMeter meter_;
    std::atomic<f32> talk_over_{1.0F};
};

}  // namespace dc::air
