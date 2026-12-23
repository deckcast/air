// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// deckcast-air: the window program of DeckCast Air. dc::app::Application reads the common options, such as
// --version, --dark and --screenshot. Air adds these options:
//
//   --demo              Use a demo library of tones and demo carts, and not the shared music library.
//   --view N            With --screenshot: show view N (1 to 4).
//   --song-info         With --screenshot: show the song information editor for the item on air.

#include <algorithm>
#include <chrono>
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
        main.set_about(about());
        main.set_quit([this] { close(); });
        main.set_toggle_mode([this] { toggle_mode(); });
        if (demo_) {
            main.set_media(demo_library(), demo_carts());
        } else {
            open_catalog();
            main.set_catalog(catalog_.get());
        }
        start_output();
        return {};
    }

    /// Shows the demo library on air, without an audio device.
    Result<void> start_screenshot(ui::Root& root) override {
        MainWindow& main = make_window(root, Settings{}, {}, {});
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
        // Play about 12 seconds, so that the deck shows a position and deck B has the next item.
        std::vector<f32> block(1024 * 2);
        for (int i = 0; i < 560; ++i) {
            studio_->output().render(block, 2);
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
        return {};
    }

    /// Gives the commands of the main window for the shortcuts.
    const dc::app::CommandTable* commands() const override { return window_ ? &window_->commands() : nullptr; }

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
        return window_.emplace(
            root, *studio_, resolver_, std::move(settings), std::move(file),
            [this](std::function<void()> task) { post(std::move(task)); }, std::move(clients));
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
        auto opened = audio::AudioOutput::open(config, studio_->output());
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
    // Each of these uses the ones above it, so the order is important.
    SwitchResolver resolver_{std::make_shared<LocalResolver>()};
    std::optional<Studio> studio_;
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
