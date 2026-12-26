// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/talk_bus.hpp>
#include <deckcast/dsp/processor.hpp>

#include <algorithm>

namespace dc::air {

namespace {

/// Adds one block to another.
void add(std::span<f32> to, std::span<const f32> from) noexcept {
    for (usize i = 0; i < to.size(); ++i) {
        to[i] += from[i];
    }
}

/// Gives the compressor settings for speech.
dsp::CompressorSettings speech_compressor() noexcept {
    dsp::CompressorSettings settings;
    settings.threshold_db = -20.0;
    settings.ratio = 3.0;
    settings.attack_ms = 5.0;
    settings.release_ms = 120.0;
    settings.makeup_db = 4.0;
    return settings;
}

}  // namespace

/// A change of the fader or the button takes 10 ms.
TalkChannel::TalkChannel(u32 sample_rate, usize max_block_frames, usize channels)
    : input_(max_block_frames * channels),
      dry_(max_block_frames * channels, 0.0F),
      wet_(dry_.size(), 0.0F),
      compressor_(sample_rate),
      meter_(sample_rate),
      air_gain_(0.0F, sample_rate / 100),
      listen_gain_(0.0F, sample_rate / 100) {
    high_pass_.set(dsp::make_biquad(dsp::BiquadType::highpass, sample_rate, 80.0, 0.707));
    compressor_.set(speech_compressor());
}

/// The meter shows the input also when the channel is off, so that the presenter can check it first.
void TalkChannel::add_to(std::span<f32> program, std::span<f32> headphones, usize channels) noexcept {
    const std::span<f32> dry(dry_.data(), program.size());
    input_.render(dry, channels);
    if (voice_.load(std::memory_order_relaxed)) {
        dsp::process_chain(dry, channels, high_pass_, compressor_);
    }
    meter_.process(dry, channels);
    const bool on = on_.load(std::memory_order_relaxed);
    const bool heard = in_headphones_.load(std::memory_order_relaxed);
    air_gain_.move_to(on ? fader_.load(std::memory_order_relaxed) : 0.0F);
    listen_gain_.move_to(listen_.load(std::memory_order_relaxed) && !(on && heard) ? 1.0F : 0.0F);
    if (!air_gain_.silent()) {
        const std::span<f32> wet(wet_.data(), program.size());
        std::copy(dry.begin(), dry.end(), wet.begin());
        air_gain_.process(wet, channels);
        add(program, wet);
        if (heard) {
            add(headphones, wet);
        }
    }
    if (!listen_gain_.silent()) {
        listen_gain_.process(dry, channels);
        add(headphones, dry);
    }
}

/// The music goes down and up in 0.3 s.
TalkBus::TalkBus(audio::AudioSource& program, u32 sample_rate, u16 channels, usize max_delay_frames,
                 usize max_block_frames)
    : program_(program),
      channels_(std::max<usize>(1, channels)),
      max_block_frames_(std::max<usize>(16, max_block_frames)),
      headphone_mix_(max_block_frames_ * channels_, 0.0F),
      headphones_({.sample_rate = sample_rate, .first_channel = 0, .channels = channels, .target_frames = 2048}),
      program_gain_(1.0F, sample_rate * 3 / 10),
      limiter_(sample_rate, channels_),
      delay_(sample_rate, channels_, max_delay_frames),
      meter_(sample_rate) {
    // Music at full level must go through without a change, so the limit is 0 dBFS.
    limiter_.set({.ceiling_db = 0.0});
    for (auto& channel : talk_) {
        channel = std::make_unique<TalkChannel>(sample_rate, max_block_frames_, channels_);
    }
}

/// Output with another channel count than the bus is silent.
void TalkBus::render(std::span<f32> interleaved, usize channels) noexcept {
    if (channels != channels_) {
        std::fill(interleaved.begin(), interleaved.end(), 0.0F);
        return;
    }
    dsp::for_each_block(interleaved, channels, max_block_frames_,
                        [this](std::span<f32> block) { render_block(block); });
}

/// The delay comes last, so that a dump removes the speech and the music together.
void TalkBus::render_block(std::span<f32> out) noexcept {
    program_.render(out, channels_);
    const bool talk = std::any_of(talk_.begin(), talk_.end(), [](const auto& channel) { return channel->on(); });
    program_gain_.move_to(talk ? talk_over_.load(std::memory_order_relaxed) : 1.0F);
    program_gain_.process(out, channels_);
    const std::span<f32> headphones(headphone_mix_.data(), out.size());
    std::copy(out.begin(), out.end(), headphones.begin());
    for (const auto& channel : talk_) {
        channel->add_to(out, headphones, channels_);
    }
    headphones_.capture(headphones, channels_);
    limiter_.process(out);
    meter_.process(out, channels_);
    delay_.process(out, channels_);
}

}  // namespace dc::air
