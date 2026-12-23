// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// deckcast-air: the window program of DeckCast Air.
//
// Options:
//   --demo              Use a demo library of tones and demo carts, and not the shared music library.
//   --screenshot FILE   Draw the window with the demo library on air into a PNG file, and stop.
//   --view N            With --screenshot: show view N (1 to 4).
//   --song-info         With --screenshot: show the song information editor for the item on air.
//   --dark              Use the dark theme.
//   --version           Write the version, the repository, the licence and the components, and stop.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <deckcast/audio/output.hpp>
#include <deckcast/base/path.hpp>
#include <deckcast/net/http.hpp>
#include <deckcast/ui/image.hpp>
#include <deckcast/ui/surface.hpp>
#include <deckcast/ui/ui.hpp>
#include <deckcast/ui/window.hpp>

#include "about_info.hpp"
#include "main_window.hpp"
#include "media.hpp"

namespace {

namespace ui = dc::ui;
namespace air = dc::air;
namespace app = dc::air::app;

/// The command-line options.
struct Args {
    bool demo{false};
    bool dark{false};
    bool version{false};
    int view{2};
    bool song_info{false};
    std::string screenshot;
};

/// Reads the options. Unknown options are ignored, so that system options do not stop the program.
Args parse_args(int argc, char** argv) {
    Args a;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--demo") == 0) {
            a.demo = true;
        } else if (std::strcmp(argv[i], "--dark") == 0) {
            a.dark = true;
        } else if (std::strcmp(argv[i], "--version") == 0) {
            a.version = true;
        } else if (std::strcmp(argv[i], "--song-info") == 0) {
            a.song_info = true;
        } else if (std::strcmp(argv[i], "--view") == 0 && i + 1 < argc) {
            a.view = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            a.screenshot = argv[++i];
        }
    }
    return a;
}

/// Gives the theme of Air.
ui::Theme theme(const Args& a) {
    return ui::Theme::make(ui::Product::air, a.dark ? ui::Mode::dark : ui::Mode::light);
}

/// Draws the window with the demo library on air, without a window system or an audio device, into a PNG file.
int screenshot(const Args& a) {
    ui::Root root(theme(a));
    app::SwitchResolver resolver(std::make_shared<air::LocalResolver>());
    air::Studio studio(air::StudioConfig{}, resolver, app::demo_opener());
    std::deque<std::function<void()>> posted;
    app::MainWindow window(root, studio, resolver, air::Settings{}, {},
                           [&posted](std::function<void()> fn) { posted.push_back(std::move(fn)); }, {});
    // A fixed time, so that the picture is the same on each run: 14:58:07 local time.
    window.set_wall_clock([] {
        std::tm t{};
        t.tm_year = 126;
        t.tm_mon = 11;
        t.tm_mday = 13;
        t.tm_hour = 14;
        t.tm_min = 58;
        t.tm_sec = 7;
        t.tm_isdst = -1;
        return std::chrono::system_clock::from_time_t(std::mktime(&t));
    });
    window.set_media(app::demo_library(), app::demo_carts());
    for (dc::usize i = 1; i < 6; ++i) {
        window.queue_library_item(i);
    }
    auto request = studio.library()[7];
    request.request = true;
    request.requested_by = "Sam (web)";
    studio.queue().insert(2, request);
    (void)studio.cue(air::DeckId::a, studio.library()[0]);
    studio.wait_for_loader();
    window.tick();
    (void)studio.play(air::DeckId::a);
    studio.set_auto(true);
    window.start_segment(2);
    window.set_link_states("Keep 0.1.0", "Off");
    // Play about 12 seconds, so that the deck shows a position and deck B has the next item.
    std::vector<float> block(1024 * 2);
    for (int i = 0; i < 560; ++i) {
        studio.output().render(block, 2);
        if (i % 8 == 0) {
            studio.wait_for_loader();
            window.tick();
        }
    }
    studio.wait_for_loader();
    window.tick();
    window.show_view(static_cast<app::View>(std::clamp(a.view, 1, 4) - 1));
    if (a.song_info) {
        window.show_song_info(0);
    }
    const ui::Size size{1440, 900};
    root.layout(size);
    root.tick(0.0);
    root.layout(size);
    ui::SoftwareSurface surface(size, 2.0f);
    root.paint(surface.begin());
    surface.end();
    if (auto ok = ui::write_png(surface.to_image(), a.screenshot); !ok.ok()) {
        std::fprintf(stderr, "deckcast-air: %s\n", ok.error().message.c_str());
        return 1;
    }
    return 0;
}

}  // namespace

/// Writes the version, draws a screenshot, or opens the main window, starts the audio and runs the event loop.
int main(int argc, char** argv) {
    const Args a = parse_args(argc, argv);
    if (a.version) {
        std::printf("%s", dc::format_about(dc::air::about_info()).c_str());
        return 0;
    }
    if (!a.screenshot.empty()) {
        return screenshot(a);
    }

    auto created = ui::App::create();
    if (!created.ok()) {
        std::fprintf(stderr, "deckcast-air: %s\n", created.error().message.c_str());
        return 1;
    }
    auto application = std::move(created).value();
    auto opened = application->open_window({"DeckCast Air", {1440, 900}, {1100, 680}}, theme(a));
    if (!opened.ok()) {
        std::fprintf(stderr, "deckcast-air: %s\n", opened.error().message.c_str());
        return 1;
    }
    ui::Window& window = *opened.value();

    const auto file = air::settings_file();
    auto loaded = air::load_settings(file);
    air::Settings settings = loaded.ok() ? loaded.value() : air::Settings{};
    app::SwitchResolver resolver(std::make_shared<air::LocalResolver>());
    air::Studio studio(air::StudioConfig{}, resolver, app::demo_opener());
    const auto clients = [] {
        return std::shared_ptr<dc::net::HttpClient>(dc::net::make_curl_client({"DeckCast-Air/0.1", {}, 5, 64U << 20U}));
    };
    // The shared music library. The demo does not use it, so that the demo tones stay out of it.
    std::unique_ptr<air::Catalog> catalog;
    if (!a.demo) {
        auto opened_catalog = air::Catalog::open_shared();
        if (opened_catalog.ok()) {
            catalog = std::move(opened_catalog).value();
        } else {
            std::fprintf(stderr, "deckcast-air: no music library: %s\n", opened_catalog.error().message.c_str());
        }
    }
    app::MainWindow main_window(
        window.root(), studio, resolver, settings, file,
        [&application](std::function<void()> fn) { application->post(std::move(fn)); }, clients);
    main_window.set_about(dc::air::about_info());
    main_window.set_quit([&application] { application->quit(); });
    window.set_on_key([&main_window](const ui::KeyEvent& event) { (void)main_window.handle_key(event); });
    if (a.demo) {
        main_window.set_media(app::demo_library(), app::demo_carts());
    } else {
        main_window.set_catalog(catalog.get());
    }
    if (!loaded.ok()) {
        std::fprintf(stderr, "deckcast-air: %s\n", loaded.error().message.c_str());
    }

    // The program output. Without a device, the window still works, and the status bar says why.
    dc::audio::OutputConfig output_config;
    output_config.sample_rate = 48000;
    output_config.channels = 2;
    output_config.latency = dc::audio::Latency::safe;
    auto output = dc::audio::AudioOutput::open(output_config, studio.output());
    if (output.ok()) {
        if (auto started = output.value()->start(); !started.ok()) {
            std::fprintf(stderr, "deckcast-air: %s\n", started.error().message.c_str());
        }
    } else {
        std::fprintf(stderr, "deckcast-air: no audio output: %s\n", output.error().message.c_str());
    }
    const int code = application->run();
    if (output.ok()) {
        (void)output.value()->stop();
    }
    return code;
}
