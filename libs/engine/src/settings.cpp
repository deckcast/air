// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/settings.hpp>
#include <deckcast/base/folders.hpp>
#include <deckcast/base/path.hpp>

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>
#include <system_error>

namespace dc::air {

namespace {

/// Gives the key of a mode in the file.
const char* mode_key(CrossfadeMode mode) noexcept {
    switch (mode) {
        case CrossfadeMode::cut: return "cut";
        case CrossfadeMode::linear: return "linear";
        case CrossfadeMode::smooth: return "smooth";
    }
    return "smooth";
}

/// Reads a mode key. An unknown key gives smooth.
CrossfadeMode mode_from_key(const std::string& key) noexcept {
    if (key == "cut") {
        return CrossfadeMode::cut;
    }
    if (key == "linear") {
        return CrossfadeMode::linear;
    }
    return CrossfadeMode::smooth;
}

/// Gives the inputs of the talk mixer as a JSON list.
nlohmann::json inputs_to_json(const std::vector<TalkInput>& inputs) {
    nlohmann::json list = nlohmann::json::array();
    for (const TalkInput& i : inputs) {
        list.push_back({{"kind", name_of(i.kind)},
                        {"name", i.name},
                        {"device_id", i.device_id},
                        {"device_name", i.device_name},
                        {"first_channel", i.first_channel},
                        {"stereo", i.stereo},
                        {"fader", i.fader},
                        {"voice", i.voice}});
    }
    return list;
}

/// Reads the settings of the Live talk view. Settings that check() refuses give the defaults, so that a wrong value in
/// the file does not stop the desk.
TalkSettings talk_from_json(const nlohmann::json& j) {
    TalkSettings t;
    for (const auto& item : j.value("inputs", nlohmann::json::array())) {
        TalkInput i;
        i.kind = talk_kind_from(item.value("kind", std::string("host")));
        i.name = item.value("name", std::string{});
        i.device_id = item.value("device_id", std::string{});
        i.device_name = item.value("device_name", std::string{});
        i.first_channel = item.value("first_channel", i.first_channel);
        i.stereo = item.value("stereo", i.stereo);
        i.fader = item.value("fader", i.fader);
        i.voice = item.value("voice", i.voice);
        t.inputs.push_back(std::move(i));
    }
    t.delay_ms = j.value("delay_ms", t.delay_ms);
    t.dump_ms = j.value("dump_ms", t.dump_ms);
    t.stretch_percent = j.value("stretch_percent", t.stretch_percent);
    t.talk_over_gain = j.value("talk_over_gain", t.talk_over_gain);
    t.callers_need_delay = j.value("callers_need_delay", t.callers_need_delay);
    t.headphones = j.value("headphones", t.headphones);
    t.headphones_device_id = j.value("headphones_device_id", t.headphones_device_id);
    t.headphones_device_name = j.value("headphones_device_name", t.headphones_device_name);
    return check(t).ok() ? t : TalkSettings{};
}

}  // namespace

/// Writes one object for each group of settings. The tokens are in the file: the file is private to the user.
std::string to_json(const Settings& s) {
    nlohmann::json weights = nlohmann::json::array();
    for (const auto& w : s.weights) {
        weights.push_back({{"category", w.category}, {"weight", w.weight}});
    }
    const nlohmann::json j = {
        {"crossfade",
         {{"mode", mode_key(s.crossfade.mode)},
          {"duration_ms", s.crossfade.duration_ms},
          {"use_outro_markers", s.crossfade.use_outro_markers}}},
        {"auto_dj",
         {{"weights", weights},
          {"artist_ms", s.rules.artist_ms},
          {"title_ms", s.rules.title_ms},
          {"album_ms", s.rules.album_ms},
          {"track_ms", s.rules.track_ms}}},
        {"gap_killer",
         {{"enabled", s.gaps.enabled},
          {"threshold_db", s.gaps.threshold_db},
          {"max_lead_ms", s.gaps.max_lead_ms},
          {"max_tail_ms", s.gaps.max_tail_ms}}},
        {"duck_gain", s.duck_gain},
        {"talk",
         {{"inputs", inputs_to_json(s.talk.inputs)},
          {"delay_ms", s.talk.delay_ms},
          {"dump_ms", s.talk.dump_ms},
          {"stretch_percent", s.talk.stretch_percent},
          {"talk_over_gain", s.talk.talk_over_gain},
          {"callers_need_delay", s.talk.callers_need_delay},
          {"headphones", s.talk.headphones},
          {"headphones_device_id", s.talk.headphones_device_id},
          {"headphones_device_name", s.talk.headphones_device_name}}},
        {"keep",
         {{"enabled", s.keep.enabled},
          {"url", s.keep.url},
          {"token", s.keep.token},
          {"host", s.keep.host},
          {"cache_folder", path_to_utf8(s.keep.cache_folder)}}},
        {"backline",
         {{"enabled", s.backline.enabled},
          {"url", s.backline.url},
          {"token", s.backline.token},
          {"channel", s.backline.channel}}},
    };
    return j.dump(2) + "\n";
}

/// Reads each value with its default.
Result<Settings> settings_from_json(std::string_view text) {
    const auto j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) {
        return Error{ErrorCode::parse, "The settings file is not a JSON object."};
    }
    Settings s;
    try {
        if (const auto c = j.find("crossfade"); c != j.end() && c->is_object()) {
            s.crossfade.mode = mode_from_key(c->value("mode", std::string("smooth")));
            s.crossfade.duration_ms = c->value("duration_ms", s.crossfade.duration_ms);
            s.crossfade.use_outro_markers = c->value("use_outro_markers", s.crossfade.use_outro_markers);
        }
        if (const auto a = j.find("auto_dj"); a != j.end() && a->is_object()) {
            if (const auto w = a->find("weights"); w != a->end() && w->is_array()) {
                for (const auto& item : *w) {
                    s.weights.push_back({item.value("category", std::string{}), item.value("weight", 1U)});
                }
            }
            s.rules.artist_ms = a->value("artist_ms", s.rules.artist_ms);
            s.rules.title_ms = a->value("title_ms", s.rules.title_ms);
            s.rules.album_ms = a->value("album_ms", s.rules.album_ms);
            s.rules.track_ms = a->value("track_ms", s.rules.track_ms);
        }
        if (const auto g = j.find("gap_killer"); g != j.end() && g->is_object()) {
            s.gaps.enabled = g->value("enabled", s.gaps.enabled);
            s.gaps.threshold_db = g->value("threshold_db", s.gaps.threshold_db);
            s.gaps.max_lead_ms = g->value("max_lead_ms", s.gaps.max_lead_ms);
            s.gaps.max_tail_ms = g->value("max_tail_ms", s.gaps.max_tail_ms);
        }
        s.duck_gain = j.value("duck_gain", s.duck_gain);
        if (const auto t = j.find("talk"); t != j.end() && t->is_object()) {
            s.talk = talk_from_json(*t);
        }
        if (const auto k = j.find("keep"); k != j.end() && k->is_object()) {
            s.keep.enabled = k->value("enabled", false);
            s.keep.url = k->value("url", std::string{});
            s.keep.token = k->value("token", std::string{});
            s.keep.host = k->value("host", u64{0});
            s.keep.cache_folder = path_from_utf8(k->value("cache_folder", std::string{}));
        }
        if (const auto b = j.find("backline"); b != j.end() && b->is_object()) {
            s.backline.enabled = b->value("enabled", false);
            s.backline.url = b->value("url", std::string{});
            s.backline.token = b->value("token", std::string{});
            s.backline.channel = b->value("channel", std::string{});
        }
    } catch (const nlohmann::json::exception& e) {
        return Error{ErrorCode::parse, std::string("A value in the settings file has the wrong type: ") + e.what()};
    }
    if (s.keep.cache_folder.empty()) {
        s.keep.cache_folder = user_data_folder() / "air" / "media-cache";
    }
    return s;
}

/// Uses the settings folder of core.
std::filesystem::path settings_file() {
    return user_settings_folder() / "air" / "settings.json";
}

/// Reads the whole file.
Result<Settings> load_settings(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return settings_from_json("{}");
    }
    std::ostringstream text;
    text << in.rdbuf();
    return settings_from_json(text.str());
}

/// Writes to a temporary file, then renames it, so that a crash does not leave half a file.
Result<void> save_settings(const Settings& settings, const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const auto temp = std::filesystem::path(file).concat(".tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) {
            return Error{ErrorCode::io, "Cannot write " + path_to_utf8(temp) + "."};
        }
        out << to_json(settings);
        if (!out) {
            return Error{ErrorCode::io, "Cannot write " + path_to_utf8(temp) + "."};
        }
    }
    std::filesystem::rename(temp, file, ec);
    if (ec) {
        return Error{ErrorCode::io, "Cannot replace " + path_to_utf8(file) + ": " + ec.message()};
    }
    return {};
}

}  // namespace dc::air
