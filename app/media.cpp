// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "media.hpp"

#include <deckcast/base/path.hpp>
#include <deckcast/base/text.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <numbers>
#include <string>
#include <system_error>

namespace dc::air::app {

namespace {

/// The extensions that the library takes, in lower case.
constexpr std::array<std::string_view, 9> kAudioExtensions{".mp3", ".flac", ".wav", ".ogg", ".opus",
                                                           ".m4a", ".aac",  ".aif", ".aiff"};

/// Tells if a file has an audio extension.
bool is_audio(const std::filesystem::path& file) {
    const std::string ext = text::ascii_lower(path_to_utf8(file.extension()));
    return std::find(kAudioExtensions.begin(), kAudioExtensions.end(), ext) != kAudioExtensions.end();
}

/// Makes a demo track: a tone of a length.
Track demo(u64 id, const char* artist, const char* title, const char* category, s64 ms, int hz) {
    Track t;
    t.id = id;
    t.artist = artist;
    t.title = title;
    t.category = category;
    t.duration_ms = ms;
    t.file = "demo:" + std::to_string(ms) + ":" + std::to_string(hz);
    return t;
}

}  // namespace

/// Splits the stem at the first " - ".
Track track_from_file(const std::filesystem::path& file) {
    Track t;
    t.file = file;
    const std::string stem = path_to_utf8(file.stem());
    const auto dash = stem.find(" - ");
    if (dash == std::string::npos) {
        t.title = stem;
    } else {
        t.artist = stem.substr(0, dash);
        t.title = stem.substr(dash + 3);
    }
    t.category = "Library";
    return t;
}

/// Lists the files of each folder, in name order, and keeps the audio files.
std::vector<std::filesystem::path> audio_files(const std::vector<std::filesystem::path>& paths) {
    std::vector<std::filesystem::path> out;
    for (const auto& p : paths) {
        std::error_code ec;
        if (std::filesystem::is_directory(p, ec)) {
            std::vector<std::filesystem::path> inside;
            for (const auto& e : std::filesystem::directory_iterator(p, ec)) {
                if (e.is_regular_file(ec) && is_audio(e.path())) {
                    inside.push_back(e.path());
                }
            }
            std::sort(inside.begin(), inside.end());
            out.insert(out.end(), inside.begin(), inside.end());
        } else if (is_audio(p)) {
            out.push_back(p);
        }
    }
    return out;
}

/// Ten songs in three categories, with tones of different pitch.
std::vector<Track> demo_library() {
    return {
        demo(1, "Night Shift", "Signal Fire", "Power", 32000, 220),
        demo(2, "The Arcs", "Long Wave", "Power", 28000, 247),
        demo(3, "Mira Vale", "Cream and Static", "Recurrent", 30000, 262),
        demo(4, "Low Orbit", "Midnight Carrier", "Gold", 26000, 294),
        demo(5, "Night Shift", "Red Light", "Recurrent", 34000, 330),
        demo(6, "Paper Radio", "Frequencies", "Power", 29000, 349),
        demo(7, "Mira Vale", "Dial Tone Heart", "Gold", 31000, 392),
        demo(8, "Coastline", "Drive Time", "Power", 27000, 440),
        demo(9, "Low Orbit", "Satellite", "Recurrent", 33000, 494),
        demo(10, "Paper Radio", "After Hours", "Gold", 30000, 523),
    };
}

/// Eight short carts.
std::vector<Track> demo_carts() {
    std::vector<Track> carts{
        demo(101, "", "Station ID", "Carts", 3000, 880),    demo(102, "", "Weather bed", "Carts", 6000, 660),
        demo(103, "", "Traffic sting", "Carts", 2000, 990), demo(104, "", "News intro", "Carts", 4000, 740),
        demo(105, "", "Laugh", "Carts", 2000, 600),         demo(106, "", "Applause", "Carts", 3000, 500),
        demo(107, "", "Sweeper", "Carts", 2500, 1046),      demo(108, "", "Top of hour", "Carts", 5000, 784),
    };
    for (auto& c : carts) {
        c.kind = TrackKind::jingle;
    }
    return carts;
}

/// The voices have no processing, so that the demo tones keep their level.
TalkSettings demo_talk() {
    TalkSettings talk;
    const auto add = [&talk](TalkKind kind, const char* name, const char* device, f32 fader) {
        TalkInput input;
        input.kind = kind;
        input.name = name;
        input.device_name = device;
        input.fader = fader;
        input.voice = false;
        talk.inputs.push_back(std::move(input));
    };
    add(TalkKind::host, "Host", "Studio mic 1", 0.75F);
    add(TalkKind::guest, "Guest 1", "Studio mic 2", 0.7F);
    add(TalkKind::guest, "Guest 2", "Studio mic 3", 0.7F);
    add(TalkKind::caller, "Line 1", "USB phone box", 0.6F);
    add(TalkKind::caller, "Line 2", "USB phone box", 0.6F);
    return talk;
}

/// Makes a sine tone at -12 dBFS with 20 ms fades at the ends, or opens the file with FFmpeg.
ReaderOpener demo_opener() {
    return [files = file_reader_opener()](const std::filesystem::path& file, u32 rate,
                                          u16 channels) -> Result<std::unique_ptr<audio::FrameReader>> {
        const std::string name = path_to_utf8(file);
        if (name.rfind("demo:", 0) != 0) {
            return files(file, rate, channels);
        }
        const auto colon = name.find(':', 5);
        const s64 ms = std::stoll(name.substr(5, colon - 5));
        const double hz = colon == std::string::npos ? 440.0 : std::stod(name.substr(colon + 1));
        formats::PcmAudio pcm;
        pcm.sample_rate = rate;
        pcm.channels = channels;
        const usize frames = static_cast<usize>(ms) * rate / 1000;
        const usize ramp = rate / 50;
        pcm.samples.resize(frames * channels);
        const auto ramp_frames = static_cast<double>(ramp);
        for (usize f = 0; f < frames; ++f) {
            const auto at = static_cast<double>(f);
            const double edge = std::min({1.0, at / ramp_frames, static_cast<double>(frames - f) / ramp_frames});
            const auto v = static_cast<f32>(0.25 * edge * std::sin(2.0 * std::numbers::pi * hz * at / rate));
            for (usize c = 0; c < channels; ++c) {
                pcm.samples[f * channels + c] = v;
            }
        }
        return std::unique_ptr<audio::FrameReader>(std::make_unique<audio::PcmReader>(std::move(pcm)));
    };
}

/// Swaps the pointer under the lock.
void SwitchResolver::replace(std::shared_ptr<MediaResolver> inner) {
    const std::lock_guard lock(mutex_);
    inner_ = std::move(inner);
}

/// Takes a copy of the pointer under the lock, so the resolve itself runs without the lock.
Result<std::filesystem::path> SwitchResolver::resolve(const Track& track) {
    if (path_to_utf8(track.file).rfind("demo:", 0) == 0) {
        return track.file;
    }
    std::shared_ptr<MediaResolver> inner;
    {
        const std::lock_guard lock(mutex_);
        inner = inner_;
    }
    return inner->resolve(track);
}

/// Writes whole seconds and three decimals.
std::string marker_text(s64 ms) {
    if (ms <= 0) {
        return {};
    }
    std::string ms_part = std::to_string(ms % 1000);
    ms_part.insert(0, 3 - ms_part.size(), '0');
    return std::to_string(ms / 1000) + "." + ms_part;
}

/// Reads "s", "s.fff" or "m:ss.fff" with std::from_chars, so that the locale has no effect.
std::optional<s64> parse_marker(std::string_view text) {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }
    if (text.empty()) {
        return s64{0};
    }
    s64 minutes = 0;
    if (const auto colon = text.find(':'); colon != std::string_view::npos) {
        const auto head = text.substr(0, colon);
        const auto [end, ec] = std::from_chars(head.data(), head.data() + head.size(), minutes);
        if (ec != std::errc{} || end != head.data() + head.size() || minutes < 0) {
            return std::nullopt;
        }
        text.remove_prefix(colon + 1);
    }
    const auto dot = text.find('.');
    const auto whole = text.substr(0, dot);
    s64 seconds = 0;
    if (!whole.empty()) {
        const auto [end, ec] = std::from_chars(whole.data(), whole.data() + whole.size(), seconds);
        if (ec != std::errc{} || end != whole.data() + whole.size() || seconds < 0) {
            return std::nullopt;
        }
    }
    s64 fraction = 0;
    if (dot != std::string_view::npos) {
        auto digits = text.substr(dot + 1);
        if (digits.empty() || digits.size() > 3) {
            return std::nullopt;
        }
        for (const char c : digits) {
            if (c < '0' || c > '9') {
                return std::nullopt;
            }
        }
        std::from_chars(digits.data(), digits.data() + digits.size(), fraction);
        for (usize i = digits.size(); i < 3; ++i) {
            fraction *= 10;
        }
    } else if (whole.empty()) {
        return std::nullopt;
    }
    return (minutes * 60 + seconds) * 1000 + fraction;
}

/// Checks each marker in order: inside the file, and cue in < intro, outro < cue out.
std::string check_markers(const Track& track) {
    const s64 length = track.duration_ms;
    const auto past_end = [length](s64 ms) { return length > 0 && ms > length; };
    if (past_end(track.cue_in_ms) || past_end(track.intro_ms) || past_end(track.outro_ms) ||
        past_end(track.cue_out_ms)) {
        return "A marker is after the end of the file.";
    }
    if (track.cue_out_ms > 0 && track.cue_out_ms <= track.cue_in_ms) {
        return "The cue out must be after the cue in.";
    }
    if (track.intro_ms > 0 && track.intro_ms <= track.cue_in_ms) {
        return "The end of the intro must be after the cue in.";
    }
    if (track.outro_ms > 0 && (track.outro_ms <= track.cue_in_ms || track.outro_ms >= track.end_ms())) {
        return "The outro must be between the cue in and the cue out.";
    }
    return {};
}

}  // namespace dc::air::app
