// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The program bus: it mixes deck A, deck B and the aux deck (carts) into the program output.
/// It does the crossfades with sample accuracy, ducks the decks under a cart, and meters each deck.

#include <deckcast/air/crossfade.hpp>
#include <deckcast/audio/source.hpp>
#include <deckcast/base/ring_buffer.hpp>
#include <deckcast/base/types.hpp>
#include <deckcast/dsp/meter.hpp>

#include <array>
#include <atomic>
#include <memory>
#include <span>
#include <vector>

namespace dc::air {

/// The decks of the studio.
enum class DeckId : u8 {
    a = 0,    ///< Deck A.
    b = 1,    ///< Deck B.
    aux = 2,  ///< The aux deck. Carts play on it, over the program.
};

/// The number of decks.
inline constexpr usize kDeckCount = 3;

/// Gives the index of a deck in arrays of kDeckCount values.
[[nodiscard]] constexpr usize index_of(DeckId deck) noexcept {
    return static_cast<usize>(deck);
}

/// Mixes the three decks. Call render() on the audio thread. Call all other functions that change
/// the bus on one control thread. The meters can be read from any thread.
class ProgramBus final : public audio::AudioSource {
public:
    /// Makes the bus. sources are the decks in the order A, B, aux; each must exist as long as the bus.
    /// max_block_frames sets the size of the work buffers. A larger render() call is done in parts.
    ProgramBus(std::array<audio::AudioSource*, kDeckCount> sources, u32 sample_rate, u16 channels = 2,
               usize max_block_frames = 1024);

    ProgramBus(const ProgramBus&) = delete;
    ProgramBus& operator=(const ProgramBus&) = delete;

    /// Sets the fader of a deck, as a linear gain. The change is smooth over one block.
    void set_fader(DeckId deck, f32 gain) noexcept;

    /// Starts a transition from one deck to another, over a number of frames. 0 frames is a cut.
    /// Gives false when the command queue is full.
    bool start_fade(DeckId from, DeckId to, CrossfadeMode mode, s64 frames) noexcept;

    /// Sets the transition gain of one deck at once, for example 1 for the first item after silence.
    /// Gives false when the command queue is full.
    bool set_live(DeckId deck, bool live) noexcept;

    /// Sets the gain of decks A and B while a cart plays on the aux deck. 1 means no ducking.
    void set_duck_gain(f32 gain) noexcept { duck_target_.store(gain, std::memory_order_relaxed); }

    /// Tells the bus if a cart plays on the aux deck. When it does, decks A and B are ducked.
    void set_aux_active(bool active) noexcept { aux_active_.store(active, std::memory_order_relaxed); }

    /// Tells if a transition is in progress. Any thread.
    [[nodiscard]] bool fading() const noexcept { return fading_out_.load(std::memory_order_acquire); }

    /// Gives the displayed level of a channel of a deck, after its fader. Any thread.
    [[nodiscard]] f32 level(DeckId deck, usize channel) const noexcept;

    /// Gives the displayed level of a channel of the program output. Any thread.
    [[nodiscard]] f32 program_level(usize channel) const noexcept;

    /// Gives the number of frames that the bus rendered. Any thread.
    [[nodiscard]] u64 frames_rendered() const noexcept { return frames_.load(std::memory_order_relaxed); }

    /// Writes the program mix to interleaved. Real-time safe.
    void render(std::span<f32> interleaved, usize channels) noexcept override;

private:
    /// A command from the control thread to the audio thread.
    struct Command {
        enum class Type : u8 { fade, live } type;  ///< The kind of command.
        DeckId from;                               ///< The outgoing deck (fade), or the deck (live).
        DeckId to;                                 ///< The incoming deck (fade).
        CrossfadeMode mode;                        ///< The mode (fade).
        bool live;                                 ///< The new state (live).
        s64 frames;                                ///< The length of the fade.
    };

    /// Applies the commands that the control thread sent. Audio thread.
    void take_commands() noexcept;

    /// Gives the transition gain of a deck at a frame offset into the current fade. Audio thread.
    [[nodiscard]] f32 fade_gain_at(usize deck, s64 offset) const noexcept;

    /// Renders one part of at most max_block_frames frames. Audio thread.
    void render_block(std::span<f32> out, usize channels) noexcept;

    std::array<audio::AudioSource*, kDeckCount> sources_;
    u16 channels_;
    usize max_block_frames_;
    std::vector<f32> scratch_;  // kDeckCount blocks of max_block_frames * channels samples.
    RingBuffer<Command> commands_{64};
    std::array<std::atomic<f32>, kDeckCount> fader_target_{};
    std::atomic<f32> duck_target_{0.5F};
    std::atomic<bool> aux_active_{false};
    std::atomic<bool> fading_out_{false};
    std::atomic<u64> frames_{0};
    dsp::PeakMeter program_meter_;
    std::array<dsp::PeakMeter, kDeckCount> meters_;

    // Audio thread state.
    std::array<f32, kDeckCount> fader_{};
    std::array<f32, kDeckCount> steady_{};  // The transition gain of each deck when no fade runs.
    f32 duck_{1.0F};
    bool fade_active_{false};
    usize fade_from_{0};
    usize fade_to_{0};
    CrossfadeMode fade_mode_{CrossfadeMode::smooth};
    s64 fade_frames_{0};
    s64 fade_pos_{0};
};

}  // namespace dc::air
