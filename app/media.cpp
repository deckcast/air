// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "media.hpp"

#include <deckcast/base/path.hpp>

#include <algorithm>
#include <array>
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
    const std::string ext = fold_case(path_to_utf8(file.extension()));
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

}  // namespace dc::air::app
