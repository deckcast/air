// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/gap_killer.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace dc::air {

namespace {

/// The number of frames in one read.
constexpr usize kBlockFrames = 4096;

/// Gives the index of the first frame with a sample above the threshold, or frames when there is none.
usize first_sound(const std::vector<f32>& samples, usize channels, f32 threshold) noexcept {
    const usize frames = samples.size() / channels;
    for (usize f = 0; f < frames; ++f) {
        for (usize c = 0; c < channels; ++c) {
            if (std::fabs(samples[f * channels + c]) > threshold) {
                return f;
            }
        }
    }
    return frames;
}

/// Gives the number of frames after the last frame with a sample above the threshold.
usize silence_after_last_sound(const std::vector<f32>& samples, usize channels, f32 threshold) noexcept {
    const usize frames = samples.size() / channels;
    for (usize f = frames; f > 0; --f) {
        for (usize c = 0; c < channels; ++c) {
            if (std::fabs(samples[(f - 1) * channels + c]) > threshold) {
                return frames - f;
            }
        }
    }
    return frames;
}

/// Reads at most a number of frames from the position of the reader.
Result<std::vector<f32>> read_frames(audio::FrameReader& reader, usize frames) {
    const usize channels = reader.channels();
    std::vector<f32> out(frames * channels);
    usize done = 0;
    while (done < frames) {
        const usize want = std::min(kBlockFrames, frames - done);
        auto got = reader.read(std::span<f32>(out.data() + done * channels, want * channels));
        if (!got.ok()) {
            return got.error();
        }
        if (got.value() == 0) {
            break;
        }
        done += got.value();
    }
    out.resize(done * channels);
    return out;
}

}  // namespace

/// Reads max_lead_ms from the start and max_tail_ms from the end. The scan of each end stops at the
/// window, so a long silence gives the window length.
Result<Gaps> find_gaps(audio::FrameReader& reader, const GapSettings& settings) {
    Gaps gaps;
    const u32 rate = reader.sample_rate();
    const usize channels = reader.channels();
    if (rate == 0 || channels == 0) {
        return Error{ErrorCode::invalid_argument, "The audio has no sample rate or no channels."};
    }
    const f32 threshold = std::pow(10.0F, settings.threshold_db / 20.0F);
    const auto to_frames = [rate](s64 ms) { return static_cast<usize>(std::max<s64>(0, ms) * rate / 1000); };
    const auto to_ms = [rate](usize frames) { return static_cast<s64>(frames) * 1000 / rate; };
    const auto length = reader.length();

    if (auto seek = reader.seek(0); !seek.ok()) {
        return seek.error();
    }
    auto head = read_frames(reader, to_frames(settings.max_lead_ms));
    if (!head.ok()) {
        return head.error();
    }
    gaps.lead_ms = to_ms(first_sound(head.value(), channels, threshold));

    if (length && *length > 0) {
        const usize tail_frames = std::min(to_frames(settings.max_tail_ms), static_cast<usize>(*length));
        if (auto seek = reader.seek(*length - static_cast<s64>(tail_frames)); !seek.ok()) {
            return seek.error();
        }
        auto tail = read_frames(reader, tail_frames);
        if (!tail.ok()) {
            return tail.error();
        }
        gaps.tail_ms = to_ms(silence_after_last_sound(tail.value(), channels, threshold));
    }
    if (auto seek = reader.seek(0); !seek.ok()) {
        return seek.error();
    }
    return gaps;
}

/// Keeps the markers that are set. A file that is all silence keeps its markers.
void apply_gaps(Track& track, const Gaps& gaps, s64 length_ms) noexcept {
    if (gaps.lead_ms + gaps.tail_ms >= length_ms) {
        return;
    }
    if (track.cue_in_ms == 0) {
        track.cue_in_ms = gaps.lead_ms;
    }
    if (track.cue_out_ms == 0 && gaps.tail_ms > 0) {
        track.cue_out_ms = length_ms - gaps.tail_ms;
    }
}

}  // namespace dc::air
