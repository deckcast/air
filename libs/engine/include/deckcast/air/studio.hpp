// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The studio: decks A and B, the aux deck for carts, the program bus, the queue and Auto DJ.
/// It does the automation on the control thread and the audio on the audio thread.

#include <deckcast/air/crossfade.hpp>
#include <deckcast/air/gap_killer.hpp>
#include <deckcast/air/media_resolver.hpp>
#include <deckcast/air/program_bus.hpp>
#include <deckcast/air/queue.hpp>
#include <deckcast/air/track.hpp>
#include <deckcast/audio/frame_reader.hpp>
#include <deckcast/audio/player.hpp>
#include <deckcast/base/result.hpp>
#include <deckcast/base/types.hpp>

#include <array>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace dc::air {

/// Opens the audio of a local file at a sample rate and a channel count.
using ReaderOpener = std::function<Result<std::unique_ptr<audio::FrameReader>>(const std::filesystem::path& file,
                                                                               u32 sample_rate, u16 channels)>;

/// Gives the opener that reads files with FFmpeg (dc_media).
[[nodiscard]] ReaderOpener file_reader_opener();

/// The settings of a studio.
struct StudioConfig {
    u32 sample_rate{48000};        ///< The sample rate of the program output.
    u16 channels{2};               ///< The channel count of the program output.
    usize max_block_frames{1024};  ///< The largest block that the bus renders in one part.
    usize buffer_frames{65536};    ///< The read-ahead of each deck.
};

/// The state of one deck.
enum class DeckState {
    empty,    ///< The deck has no item.
    loading,  ///< The deck finds and opens the file of its item.
    ready,    ///< The item is loaded and stopped.
    playing,  ///< The item plays.
    paused,   ///< The item is paused.
};

/// What the window shows for a deck.
struct DeckView {
    DeckState state{DeckState::empty};  ///< The state.
    std::optional<Track> track;         ///< The item, when the deck has one.
    s64 position_ms{0};                 ///< The play position, in ms from the start of the file.
    s64 remaining_ms{0};                ///< The time to the end of play (cue out).
    bool on_air{false};                 ///< The deck is the program deck.
    f32 level_left{0.0F};               ///< The level of the left channel, as a linear gain.
    f32 level_right{0.0F};              ///< The level of the right channel, as a linear gain.
};

/// The studio. Call all functions on one control thread (the UI thread), except output(), which the
/// audio output uses on the audio thread. The resolver must exist as long as the studio.
class Studio {
public:
    /// Makes the studio and starts its loader thread.
    Studio(StudioConfig config, MediaResolver& resolver, ReaderOpener opener);

    /// Stops the loader thread.
    ~Studio();

    Studio(const Studio&) = delete;
    Studio& operator=(const Studio&) = delete;

    /// Gives the audio source of the program output.
    [[nodiscard]] audio::AudioSource& output() noexcept { return *bus_; }

    /// Gives the program bus, for the meters.
    [[nodiscard]] const ProgramBus& bus() const noexcept { return *bus_; }

    /// Puts an item on a deck. The deck finds and opens the file on the loader thread; tick() then
    /// loads it. A deck that plays on air cannot take a new item.
    [[nodiscard]] Result<void> cue(DeckId deck, Track track);

    /// Starts a deck. On deck A or B, this is a manual start of the item: it goes on air at once with
    /// the transition, as start_next() does. On the aux deck, the cart plays over the program.
    [[nodiscard]] Result<void> play(DeckId deck);

    /// Pauses a deck.
    void pause(DeckId deck);

    /// Stops a deck and moves it back to the cue in point.
    void stop(DeckId deck);

    /// Removes the item from a deck that does not play.
    void eject(DeckId deck);

    /// Cues a cart on the aux deck and plays it when it is loaded.
    [[nodiscard]] Result<void> play_cart(Track cart);

    /// Starts the next item now, with the transition. The next item is the one on the other deck, or
    /// the first item of the queue, or a pick of the rotation when Auto DJ is on.
    [[nodiscard]] Result<void> start_next();

    /// Turns Auto DJ on or off. With Auto DJ on, the studio starts each next item at its transition
    /// point and fills an empty queue from the library.
    void set_auto(bool on) noexcept { auto_ = on; }

    /// Tells if Auto DJ is on.
    [[nodiscard]] bool auto_dj() const noexcept { return auto_; }

    /// Sets the transitions.
    void set_crossfade(const CrossfadeSettings& settings) noexcept { crossfade_ = settings; }

    /// Gives the transitions.
    [[nodiscard]] const CrossfadeSettings& crossfade() const noexcept { return crossfade_; }

    /// Sets the gap killer. The setting applies to the items that load after the call.
    void set_gap_killer(const GapSettings& settings) noexcept { gaps_ = settings; }

    /// Gives the gap killer settings.
    [[nodiscard]] const GapSettings& gap_killer() const noexcept { return gaps_; }

    /// Removes and gives the items that went on air since the last call, oldest first. The window
    /// writes them to the play history of the library.
    [[nodiscard]] std::vector<Track> take_played();

    /// Sets the gain of decks A and B under a cart.
    void set_duck_gain(f32 gain) noexcept { bus_->set_duck_gain(gain); }

    /// Sets the library that Auto DJ picks from.
    void set_library(std::vector<Track> library);

    /// Gives the library.
    [[nodiscard]] const std::vector<Track>& library() const noexcept { return library_; }

    /// Gives the queue.
    [[nodiscard]] Queue& queue() noexcept { return queue_; }

    /// Gives the rotation.
    [[nodiscard]] broadcast::Rotation& rotation() noexcept { return rotation_; }

    /// Runs the automation: it loads opened files, cues the next item, starts transitions and stops
    /// items at their cue out. Call it 20 to 60 times each second. now_ms is the wall clock in ms.
    void tick(s64 now_ms);

    /// Gives what the window shows for a deck.
    [[nodiscard]] DeckView view(DeckId deck) const;

    /// Gives the deck on air (A or B), when one is.
    [[nodiscard]] std::optional<DeckId> on_air() const noexcept { return on_air_; }

    /// Gives the time until the item on air reaches its transition point. 0 when no item is on air.
    [[nodiscard]] s64 ms_to_next() const;

    /// Removes and gives the messages for the event log, oldest first.
    [[nodiscard]] std::vector<std::string> take_messages();

    /// Waits until the loader thread has no work. For the tests.
    void wait_for_loader();

private:
    /// One deck.
    struct Deck {
        std::unique_ptr<audio::Player> player;  ///< The player.
        DeckState state{DeckState::empty};      ///< The state.
        std::optional<Track> track;             ///< The item.
        u64 load_id{0};                         ///< The current load job, to drop the results of old jobs.
    };

    /// A file that the loader opened, for one deck.
    struct Loaded {
        usize deck{0};                                       ///< The deck.
        u64 load_id{0};                                      ///< The load job.
        Result<std::unique_ptr<audio::FrameReader>> reader;  ///< The reader, or the error.
        std::optional<Gaps> gaps;                            ///< The silence at the ends, when the gap killer ran.
    };

    /// A job of the loader thread.
    struct Job {
        usize deck{0};     ///< The deck.
        u64 load_id{0};    ///< The load job.
        Track track;       ///< The item.
        GapSettings gaps;  ///< The gap killer settings at the time of the cue.
    };

    /// The body of the loader thread.
    void loader_main();

    /// Loads the files that the loader opened into their players.
    void take_loaded();

    /// Picks a song from the library for Auto DJ. Gives no value for an empty library.
    [[nodiscard]] std::optional<broadcast::RotationPick> pick_song(s64 now_ms);

    /// Gives the next item for a deck: the queue, then the rotation when Auto DJ is on.
    std::optional<Track> next_item(s64 now_ms);

    /// Puts the item on air on a deck: starts the transition and records the play.
    void go_on_air(usize deck, s64 now_ms);

    /// Gives the position of a deck in ms.
    [[nodiscard]] s64 position_ms(usize deck) const;

    /// Converts ms to frames at the sample rate.
    [[nodiscard]] s64 to_frames(s64 ms) const noexcept;

    /// Unloads a deck after its item played to the end or faded out.
    void eject_after_play(usize deck);

    /// Adds a message for the event log.
    void message(std::string text);

    StudioConfig config_;
    MediaResolver& resolver_;
    ReaderOpener opener_;
    std::array<Deck, kDeckCount> decks_;
    std::unique_ptr<ProgramBus> bus_;
    Queue queue_;
    broadcast::Rotation rotation_;
    std::vector<Track> library_;
    CrossfadeSettings crossfade_;
    bool auto_{false};
    std::optional<DeckId> on_air_;
    std::optional<usize> fading_deck_;
    std::optional<usize> start_when_ready_;
    s64 fade_end_ms_{0};
    bool cart_pending_{false};
    s64 last_now_ms_{0};
    u64 next_load_id_{1};
    std::vector<std::string> messages_;
    std::vector<Track> played_;
    GapSettings gaps_;

    std::mutex mutex_;
    std::condition_variable wake_;
    std::condition_variable idle_;
    std::deque<Job> jobs_;
    std::vector<Loaded> loaded_;
    bool busy_{false};
    bool stop_{false};
    std::thread loader_;
};

}  // namespace dc::air
