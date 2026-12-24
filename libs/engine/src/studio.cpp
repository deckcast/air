// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/studio.hpp>
#include <deckcast/audio/file_reader.hpp>

#include <algorithm>
#include <utility>

namespace dc::air {

namespace {

/// Gives the other program deck: A for B, and B for A or aux.
usize other_deck(usize deck) noexcept {
    return deck == index_of(DeckId::a) ? index_of(DeckId::b) : index_of(DeckId::a);
}

/// Gives the deck of an index.
DeckId deck_of(usize index) noexcept {
    return static_cast<DeckId>(index);
}

/// Gives "Artist - Title", or the title alone.
std::string display_name(const Track& t) {
    return t.artist.empty() ? t.title : t.artist + " - " + t.title;
}

}  // namespace

/// Opens files with FFmpeg through dc_audio.
ReaderOpener file_reader_opener() {
    return [](const std::filesystem::path& file, u32 sample_rate, u16 channels) {
        return audio::open_file_reader(file, sample_rate, channels);
    };
}

/// Makes the three players, the bus over them, and the loader thread.
Studio::Studio(StudioConfig config, MediaResolver& resolver, ReaderOpener opener)
    : config_(config), resolver_(resolver), opener_(std::move(opener)) {
    std::array<audio::AudioSource*, kDeckCount> sources{};
    for (usize i = 0; i < kDeckCount; ++i) {
        decks_[i].player = std::make_unique<audio::Player>(
            audio::PlayerConfig{config_.sample_rate, config_.channels, config_.buffer_frames});
        sources[i] = decks_[i].player.get();
    }
    bus_ = std::make_unique<ProgramBus>(sources, config_.sample_rate, config_.channels, config_.max_block_frames);
    loader_ = std::thread([this] { loader_main(); });
}

/// Tells the loader thread to stop and waits for it.
Studio::~Studio() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (loader_.joinable()) {
        loader_.join();
    }
}

/// Takes one job at a time: resolve the file, then open it. Both can take time (network, disk).
void Studio::loader_main() {
    std::unique_lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
        if (stop_) {
            return;
        }
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        busy_ = true;
        lock.unlock();
        Result<std::unique_ptr<audio::FrameReader>> reader = Error{ErrorCode::internal, "Not opened."};
        std::optional<Gaps> gaps;
        auto path = resolver_.resolve(job.track);
        if (path.ok()) {
            reader = opener_(path.value(), config_.sample_rate, config_.channels);
        } else {
            reader = path.error();
        }
        // The gap killer reads the two ends of the file here, so that the UI thread does not wait.
        if (reader.ok() && job.gaps.enabled) {
            if (auto found = find_gaps(*reader.value(), job.gaps); found.ok()) {
                gaps = found.value();
            }
        }
        lock.lock();
        loaded_.push_back(Loaded{job.deck, job.load_id, std::move(reader), gaps});
        busy_ = false;
        idle_.notify_all();
    }
}

/// Waits until the queue of jobs is empty and no job runs.
void Studio::wait_for_loader() {
    std::unique_lock lock(mutex_);
    idle_.wait(lock, [this] { return jobs_.empty() && !busy_; });
}

/// Starts a load job. A deck that plays on air, or a cart that plays, keeps its item.
Result<void> Studio::cue(DeckId deck, Track track) {
    const usize d = index_of(deck);
    Deck& k = decks_[d];
    if (k.state == DeckState::playing && (deck == DeckId::aux || on_air_ == deck)) {
        return Error{ErrorCode::conflict, "The deck plays. Stop it before you load a new item."};
    }
    if (fading_deck_ == d) {
        return Error{ErrorCode::conflict, "The deck fades out. Wait until the fade ends."};
    }
    k.player->pause();
    k.player->unload();
    k.state = DeckState::loading;
    k.track = track;
    k.load_id = next_load_id_++;
    {
        const std::lock_guard lock(mutex_);
        jobs_.push_back(Job{d, k.load_id, std::move(track), gaps_});
    }
    wake_.notify_one();
    return {};
}

/// Moves the opened readers into the players, on the control thread as Player requires.
void Studio::take_loaded() {
    std::vector<Loaded> done;
    {
        const std::lock_guard lock(mutex_);
        done.swap(loaded_);
    }
    for (auto& l : done) {
        Deck& k = decks_[l.deck];
        if (l.load_id != k.load_id || k.state != DeckState::loading) {
            continue;
        }
        const std::string name = k.track ? display_name(*k.track) : std::string();
        Result<void> loaded =
            l.reader.ok() ? k.player->load(std::move(l.reader).value()) : Result<void>(l.reader.error());
        if (!loaded.ok()) {
            message("Cannot load " + name + ": " + loaded.error().message);
            k.state = DeckState::empty;
            k.track.reset();
            if (l.deck == index_of(DeckId::aux)) {
                cart_pending_ = false;
            }
            continue;
        }
        if (const auto frames = k.player->length()) {
            const s64 length_ms = *frames * 1000 / config_.sample_rate;
            if (k.track->duration_ms == 0) {
                k.track->duration_ms = length_ms;
            }
            if (l.gaps) {
                apply_gaps(*k.track, *l.gaps, length_ms);
            }
        }
        k.player->seek(to_frames(k.track->cue_in_ms));
        k.state = DeckState::ready;
        if (l.deck == index_of(DeckId::aux) && cart_pending_) {
            cart_pending_ = false;
            (void)play(DeckId::aux);
        }
    }
}

/// See the header. A start on a program deck that is not on air is a manual start of the next item.
Result<void> Studio::play(DeckId deck) {
    const usize d = index_of(deck);
    Deck& k = decks_[d];
    if (k.state == DeckState::loading) {
        if (deck == DeckId::aux) {
            cart_pending_ = true;
            return {};
        }
        return Error{ErrorCode::conflict, "The deck still loads its item."};
    }
    if (k.state == DeckState::empty) {
        return Error{ErrorCode::not_found, "The deck has no item."};
    }
    if (k.state == DeckState::playing) {
        return {};
    }
    if (deck == DeckId::aux) {
        k.player->play();
        k.state = DeckState::playing;
        bus_->set_aux_active(true);
        return {};
    }
    if (on_air_ == deck) {
        k.player->play();
        k.state = DeckState::playing;
        return {};
    }
    go_on_air(d, last_now_ms_);
    return {};
}

/// Pauses the player. A cart that pauses stops the ducking.
void Studio::pause(DeckId deck) {
    Deck& k = decks_[index_of(deck)];
    if (k.state != DeckState::playing) {
        return;
    }
    k.player->pause();
    k.state = DeckState::paused;
    if (deck == DeckId::aux) {
        bus_->set_aux_active(false);
    }
}

/// Pauses and seeks to the cue in. A program deck that stops goes off air.
void Studio::stop(DeckId deck) {
    const usize d = index_of(deck);
    Deck& k = decks_[d];
    if (k.state != DeckState::playing && k.state != DeckState::paused) {
        return;
    }
    k.player->pause();
    k.player->seek(to_frames(k.track ? k.track->cue_in_ms : 0));
    k.state = DeckState::ready;
    if (deck == DeckId::aux) {
        bus_->set_aux_active(false);
    } else if (on_air_ == deck) {
        bus_->set_live(deck, false);
        on_air_.reset();
    }
    if (fading_deck_ == d) {
        fading_deck_.reset();
    }
}

/// Unloads the player. The load ID changes, so a load that runs for the deck has no effect.
void Studio::eject(DeckId deck) {
    const usize d = index_of(deck);
    Deck& k = decks_[d];
    if (k.state == DeckState::playing) {
        return;
    }
    k.player->unload();
    k.state = DeckState::empty;
    k.track.reset();
    k.load_id = next_load_id_++;
    if (deck == DeckId::aux) {
        cart_pending_ = false;
    }
}

/// Cues the cart on the aux deck and asks to play it when it is loaded.
Result<void> Studio::play_cart(Track cart) {
    if (decks_[index_of(DeckId::aux)].state == DeckState::playing) {
        stop(DeckId::aux);
    }
    if (auto r = cue(DeckId::aux, std::move(cart)); !r.ok()) {
        return r;
    }
    cart_pending_ = true;
    return {};
}

/// Keeps the library, and gives it to the rotation, which makes its index.
void Studio::set_library(std::vector<Track> library) {
    library_ = std::move(library);
    std::vector<broadcast::RotationItem> items(library_.size());
    std::transform(library_.begin(), library_.end(), items.begin(), rotation_item);
    rotation_.set_library(items);
}

/// Uses the weights first. When no song has a category with a weight, picks from all the songs, so that the station
/// does not go silent.
std::optional<broadcast::RotationPick> Studio::pick_song(s64 now_ms) {
    auto pick = rotation_.pick(now_ms);
    if (!pick && !library_.empty()) {
        const auto weights = rotation_.weights();
        rotation_.set_weights({});
        pick = rotation_.pick(now_ms);
        rotation_.set_weights(weights);
        message("Auto DJ: no song has a category with a weight, so it ignored the weights for one pick.");
    }
    return pick;
}

/// Takes the queue first. Auto DJ picks from the library only when the queue is empty.
std::optional<Track> Studio::next_item(s64 now_ms) {
    if (auto t = queue_.pop_front()) {
        return t;
    }
    if (!auto_) {
        return std::nullopt;
    }
    const auto pick = pick_song(now_ms);
    if (!pick) {
        return std::nullopt;
    }
    if (pick->relaxed) {
        message("Auto DJ: no song obeyed the separation rules, so it ignored them for one pick.");
    }
    return library_[pick->index];
}

/// Starts the deck, and fades out the deck on air when one plays.
void Studio::go_on_air(usize deck, s64 now_ms) {
    Deck& k = decks_[deck];
    k.player->play();
    k.state = DeckState::playing;
    const auto old = on_air_ ? std::optional<usize>(index_of(*on_air_)) : std::nullopt;
    if (old && *old != deck && decks_[*old].state == DeckState::playing) {
        const Deck& o = decks_[*old];
        s64 length = 0;
        if (crossfade_.mode != CrossfadeMode::cut && o.track) {
            length =
                std::clamp<s64>(crossfade_.duration_ms, 0, std::max<s64>(0, o.track->end_ms() - position_ms(*old)));
        }
        (void)bus_->start_fade(deck_of(*old), deck_of(deck), crossfade_.mode, to_frames(length));
        fading_deck_ = *old;
        fade_end_ms_ = now_ms + length;
    } else {
        (void)bus_->set_live(deck_of(other_deck(deck)), false);
        (void)bus_->set_live(deck_of(deck), true);
    }
    on_air_ = deck_of(deck);
    if (k.track) {
        rotation_.record(rotation_item(*k.track), now_ms);
        played_.push_back(*k.track);
        message("On air: " + display_name(*k.track));
    }
}

/// Starts the other deck. An empty deck loads the next item and starts when it is ready.
Result<void> Studio::start_next() {
    usize target = on_air_ ? other_deck(index_of(*on_air_)) : index_of(DeckId::a);
    if (!on_air_ && decks_[target].state == DeckState::empty && decks_[index_of(DeckId::b)].state != DeckState::empty) {
        target = index_of(DeckId::b);
    }
    Deck& k = decks_[target];
    if (k.state == DeckState::ready || k.state == DeckState::paused) {
        go_on_air(target, last_now_ms_);
        return {};
    }
    if (k.state == DeckState::empty) {
        if (fading_deck_ == target) {
            return Error{ErrorCode::conflict, "The next deck still fades out."};
        }
        auto item = next_item(last_now_ms_);
        if (!item) {
            return Error{ErrorCode::not_found, "The queue is empty."};
        }
        if (auto r = cue(deck_of(target), std::move(*item)); !r.ok()) {
            return r;
        }
    }
    start_when_ready_ = target;
    return {};
}

/// Runs the automation. See the header.
void Studio::tick(s64 now_ms) {
    last_now_ms_ = now_ms;
    take_loaded();

    // An item that a manual start waits for.
    if (start_when_ready_ && decks_[*start_when_ready_].state == DeckState::ready) {
        go_on_air(*start_when_ready_, now_ms);
        start_when_ready_.reset();
    }

    // Stop items at their cue out or at the end of the file.
    for (usize d = 0; d < kDeckCount; ++d) {
        Deck& k = decks_[d];
        if (k.state != DeckState::playing || !k.track) {
            continue;
        }
        const s64 end = k.track->end_ms();
        if (k.player->ended() || (end > 0 && position_ms(d) >= end)) {
            k.player->pause();
            if (fading_deck_ == d) {
                fading_deck_.reset();
            }
            eject_after_play(d);
        }
    }

    // The end of a fade: unload the deck that faded out.
    if (fading_deck_ && (!bus_->fading() || now_ms > fade_end_ms_ + 2000)) {
        const usize d = *fading_deck_;
        fading_deck_.reset();
        decks_[d].player->pause();
        eject_after_play(d);
    }

    if (!auto_) {
        return;
    }
    const usize air = on_air_ ? index_of(*on_air_) : index_of(DeckId::b);
    const usize next = other_deck(air);
    if (decks_[next].state == DeckState::empty && fading_deck_ != next && !start_when_ready_) {
        if (auto item = next_item(now_ms)) {
            (void)cue(deck_of(next), std::move(*item));
        }
    }
    if (decks_[next].state != DeckState::ready) {
        return;
    }
    const Deck& a = decks_[air];
    const bool air_plays = on_air_ && a.state == DeckState::playing && a.track;
    if (!air_plays || position_ms(air) >= transition_start_ms(*a.track, crossfade_)) {
        go_on_air(next, now_ms);
    }
}

/// Unloads a deck after its item played. A program deck goes off air; a cart stops the ducking.
void Studio::eject_after_play(usize deck) {
    Deck& k = decks_[deck];
    k.state = DeckState::paused;
    if (deck == index_of(DeckId::aux)) {
        bus_->set_aux_active(false);
    } else if (on_air_ && index_of(*on_air_) == deck) {
        (void)bus_->set_live(deck_of(deck), false);
    }
    eject(deck_of(deck));
}

/// Reads the player and the meters.
DeckView Studio::view(DeckId deck) const {
    const usize d = index_of(deck);
    const Deck& k = decks_[d];
    DeckView v;
    v.state = k.state;
    v.track = k.track;
    if (k.state != DeckState::empty && k.state != DeckState::loading) {
        v.position_ms = position_ms(d);
        v.remaining_ms = k.track ? std::max<s64>(0, k.track->end_ms() - v.position_ms) : 0;
    }
    v.on_air = on_air_ == deck && k.state == DeckState::playing;
    v.level_left = bus_->level(deck, 0);
    v.level_right = bus_->level(deck, config_.channels > 1 ? 1 : 0);
    return v;
}

/// Gives the time from the position to the transition point of the item on air.
s64 Studio::ms_to_next() const {
    if (!on_air_) {
        return 0;
    }
    const usize d = index_of(*on_air_);
    const Deck& k = decks_[d];
    if (k.state != DeckState::playing || !k.track) {
        return 0;
    }
    return std::max<s64>(0, transition_start_ms(*k.track, crossfade_) - position_ms(d));
}

/// Converts the frame position of the player.
s64 Studio::position_ms(usize deck) const {
    return decks_[deck].player->position() * 1000 / config_.sample_rate;
}

/// Rounds down.
s64 Studio::to_frames(s64 ms) const noexcept {
    return ms * config_.sample_rate / 1000;
}

/// Keeps at most 200 messages, so a window that does not read them does not grow the memory.
void Studio::message(std::string text) {
    if (messages_.size() >= 200) {
        messages_.erase(messages_.begin());
    }
    messages_.push_back(std::move(text));
}

/// Moves the played items out.
std::vector<Track> Studio::take_played() {
    std::vector<Track> out;
    out.swap(played_);
    return out;
}

/// Moves the messages out.
std::vector<std::string> Studio::take_messages() {
    std::vector<std::string> out;
    out.swap(messages_);
    return out;
}

}  // namespace dc::air
