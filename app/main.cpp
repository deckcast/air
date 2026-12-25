// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// deckcast-air: the window program of DeckCast Air. dc::app::Application reads the common options, such as
// --version, --dark and --screenshot. Air adds these options:
//
//   --demo              Use a demo library of tones and demo carts, and not the shared music library.
//   --view N            With --screenshot: show view N (1 to 4).
//   --talk-settings     With --screenshot: show the settings of the Live talk view.
//   --song-info         With --screenshot: show the song information editor for the item on air.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <deckcast/app/application.hpp>
#include <deckcast/audio/output.hpp>
#include <deckcast/net/http.hpp>

#include "about_info.hpp"
#include "main_window.hpp"
#include "media.hpp"

namespace dc::air::app {

namespace {

/// Writes a message to the standard error output, with the name of the program.
void print_error(const std::string& message) {
    std::fprintf(stderr, "deckcast-air: %s\n", message.c_str());
}

/// Gives a fixed time, so that the screenshot is the same on each run: 14:58:07 local time.
std::chrono::system_clock::time_point screenshot_time() {
    std::tm t{};
    t.tm_year = 126;
    t.tm_mon = 11;
    t.tm_mday = 13;
    t.tm_hour = 14;
    t.tm_min = 58;
    t.tm_sec = 7;
    t.tm_isdst = -1;
    return std::chrono::system_clock::from_time_t(std::mktime(&t));
}

/// The Air program: the studio, the main window and the program output.
class Program final : public dc::app::Application {
public:
    /// Makes the program.
    Program()
        : Application({.program = "deckcast-air",
                       .title = "DeckCast Air",
                       .product = ui::Product::air,
                       .size = {1440, 900},
                       .min_size = {1100, 680},
                       .mode = ui::Mode::light,
                       .about = about_info}) {}

protected:
    /// Reads the options of Air.
    bool on_option(const std::string& option, dc::app::Arguments& rest) override {
        if (option == "--demo") {
            demo_ = true;
        } else if (option == "--song-info") {
            song_info_ = true;
        } else if (option == "--talk-settings") {
            talk_settings_ = true;
        } else if (option == "--view") {
            view_ = std::atoi(rest.next().value_or("").c_str());
        } else {
            return false;
        }
        return true;
    }

    /// Opens the settings, the library, the main window and the program output.
    Result<void> start(ui::Window& window) override {
        const auto file = settings_file();
        auto loaded = load_settings(file);
        if (!loaded.ok()) {
            print_error(loaded.error().message);
        }
        MainWindow& main = make_window(window.root(), loaded.ok() ? loaded.value() : Settings{}, file, [] {
            return std::shared_ptr<net::HttpClient>(net::make_curl_client({"DeckCast-Air/0.1", {}, 5, 64U << 20U}));
        });
        attach(main);
        if (demo_) {
            main.set_media(demo_library(), demo_carts());
        } else {
            open_catalog();
            main.set_catalog(catalog_.get());
        }
        start_output();
        main.connect_talk();
        return {};
    }

    /// Shows the demo library on air, without an audio device.
    Result<void> start_screenshot(ui::Root& root) override {
        Settings settings;
        settings.talk = demo_talk();
        MainWindow& main = make_window(root, settings, {}, {});
        main.set_wall_clock(screenshot_time);
        main.set_media(demo_library(), demo_carts());
        for (usize i = 1; i < 6; ++i) {
            main.queue_library_item(i);
        }
        auto request = studio_->library()[7];
        request.request = true;
        request.requested_by = "Sam (web)";
        studio_->queue().insert(2, request);
        (void)studio_->cue(DeckId::a, studio_->library()[0]);
        studio_->wait_for_loader();
        main.tick();
        (void)studio_->play(DeckId::a);
        studio_->set_auto(true);
        main.start_segment(2);
        main.set_link_states("Keep 0.1.0", "Off");
        show_guests();
        // Play about 12 seconds, so that the deck shows a position and deck B has the next item.
        std::vector<f32> block(1024 * 2);
        for (int i = 0; i < 560; ++i) {
            speak(i);
            desk_->output().render(block, 2);
            if (i % 8 == 0) {
                studio_->wait_for_loader();
                main.tick();
            }
        }
        studio_->wait_for_loader();
        main.tick();
        main.show_view(static_cast<View>(std::clamp(view_, 1, 4) - 1));
        if (song_info_) {
            main.show_song_info(0);
        }
        if (talk_settings_) {
            (void)main.commands().run("live.settings");
        }
        return {};
    }

    /// Stops the program output.
    void stop() override {
        if (output_) {
            (void)output_->stop();
        }
    }

private:
    /// Makes the studio and the main window in a root. An empty clients function means no network.
    MainWindow& make_window(ui::Root& root, Settings settings, std::filesystem::path file, ClientFactory clients) {
        studio_.emplace(StudioConfig{}, resolver_, demo_opener());
        desk_.emplace(LiveDeskConfig{}, studio_->output());
        return window_.emplace(
            root, *studio_, *desk_, resolver_, std::move(settings), std::move(file),
            [this](std::function<void()> task) { post(std::move(task)); }, std::move(clients));
    }

    /// Fills the talk mixer for the screenshot, without a device.
    void show_guests() {
        const s64 now =
            std::chrono::duration_cast<std::chrono::milliseconds>(screenshot_time().time_since_epoch()).count();
        const s64 start = now - 134'000;
        for (usize i = 0; i < desk_->size(); ++i) {
            desk_->simulate_connection(i, i != 2);
        }
        desk_->start_delay(now - 460'000);
        desk_->advance(start);
        (void)desk_->describe_guest(1, "Ana R.", "The new bridge", start);
        (void)desk_->set_ready(1, start);
        (void)desk_->set_on(1, true, start);
        (void)desk_->describe_guest(3, "Jess", "A story about the bridge, short and clear", start);
        (void)desk_->set_ready(3, start);
        (void)desk_->describe_guest(4, "Marcus", "Wants to greet a friend", start);
        (void)desk_->set_on(0, true, now);
    }

    /// Sends a tone with a slow change of the level into each input, for the meters of the screenshot.
    void speak(int block_index) {
        static constexpr std::array<f32, 5> kLevels{0.35F, 0.22F, 0.0F, 0.08F, 0.02F};
        std::vector<f32> tone(1024);
        for (usize i = 0; i < desk_->size(); ++i) {
            for (usize f = 0; f < tone.size(); ++f) {
                const auto at = static_cast<f64>(static_cast<usize>(block_index) * tone.size() + f);
                tone[f] = kLevels[i % kLevels.size()] * static_cast<f32>(std::sin(at * 0.03));
            }
            desk_->sink(i).capture(tone, 1);
        }
    }

    /// Opens the shared music library. Without it, Air keeps the library in memory. The demo does not call this, so
    /// that the demo tones stay out of the library.
    void open_catalog() {
        auto opened = Catalog::open_shared();
        if (opened.ok()) {
            catalog_ = std::move(opened).value();
        } else {
            print_error("no music library: " + opened.error().message);
        }
    }

    /// Opens and starts the program output. Without a device, the window still works.
    void start_output() {
        audio::OutputConfig config;
        config.sample_rate = 48000;
        config.channels = 2;
        config.latency = audio::Latency::safe;
        auto opened = audio::AudioOutput::open(config, desk_->output());
        if (!opened.ok()) {
            print_error("no audio output: " + opened.error().message);
            return;
        }
        output_ = std::move(opened).value();
        if (auto started = output_->start(); !started.ok()) {
            print_error(started.error().message);
        }
    }

    bool demo_{false};
    int view_{2};
    bool song_info_{false};
    bool talk_settings_{false};
    // Each of these uses the ones above it, so the order is important.
    SwitchResolver resolver_{std::make_shared<LocalResolver>()};
    std::optional<Studio> studio_;
    std::optional<LiveDesk> desk_;
    std::unique_ptr<Catalog> catalog_;
    std::optional<MainWindow> window_;
    std::unique_ptr<audio::AudioOutput> output_;
};

}  // namespace
}  // namespace dc::air::app

/// Runs Air and gives the exit code.
int main(int argc, char** argv) {
    return dc::air::app::Program().run(argc, argv);
}
