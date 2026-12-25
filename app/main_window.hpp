// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The main window of Air: the menu bar, the header with the view tabs, the clock and the segment timer,
/// the views, and the status bar with the connection states. See docs/window.md.

#include "live_talk.hpp"
#include "media.hpp"

#include <deckcast/air/backline.hpp>
#include <deckcast/air/catalog.hpp>
#include <deckcast/air/live_desk.hpp>
#include <deckcast/air/settings.hpp>
#include <deckcast/air/studio.hpp>
#include <deckcast/app/main_window.hpp>
#include <deckcast/app/panel_view.hpp>
#include <deckcast/base/about.hpp>
#include <deckcast/broadcast/segment_timer.hpp>
#include <deckcast/ui/ui.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace dc::net {
class HttpClient;
}

namespace dc::air::app {

/// The views of the program. Each view is a layout for one task of the presenter. The user can change the views and
/// make more views.
enum class View {
    auto_dj,         ///< Auto DJ: the rotation and the transitions.
    requests_decks,  ///< Requests and decks: the decks, the carts, the queue and the library.
    live_talk,       ///< Live talk: the microphones, the broadcast delay, the guests and the calls.
    vinyl,           ///< Vinyl: two DJ decks as in Floor (milestone 7).
};

using dc::app::Post;

/// Makes the HTTP client for the media server and the station server. An empty function means no network.
using ClientFactory = std::function<std::shared_ptr<net::HttpClient>()>;

/// Gives the time of the wall clock. The screenshot uses a fixed time.
using WallClock = std::function<std::chrono::system_clock::time_point()>;

/// The main window. Call all functions on the UI thread.
class MainWindow final : public dc::app::MainWindow {
public:
    /// Builds the window in the root. The studio, the desk and the resolver must exist as long as the window. The
    /// window gives the settings to the desk, but connect_talk() opens the devices.
    MainWindow(ui::Root& root, Studio& studio, LiveDesk& desk, SwitchResolver& resolver, Settings settings,
               std::filesystem::path settings_file, Post post, ClientFactory clients);

    /// Stops the connection checks.
    ~MainWindow() override;

    /// Shows a view of the program. Does nothing when the user deleted it.
    void show_view(View view);

    /// Gives the id of the view on the screen, for example "requests_decks".
    [[nodiscard]] const std::string& view_id() const;

    /// Uses the shared music library. The window reads its tracks into the studio, adds files to it, saves the
    /// song information in it and logs each play in it. The catalog must exist as long as the window. A null
    /// catalog keeps the library in memory only.
    void set_catalog(Catalog* catalog);

    /// Adds files and folders to the library.
    void add_to_library(const std::vector<std::filesystem::path>& paths);

    /// Replaces the library and the carts, for the demo.
    void set_media(std::vector<Track> library, std::vector<Track> carts);

    /// Adds a library item to the end of the queue.
    void queue_library_item(usize index);

    /// Shows the song information editor for a library item.
    void show_song_info(usize index);

    /// Writes the changed tags and markers of a library item: into the studio, the queue and the catalog.
    /// Gives an error when the markers are not correct or the catalog cannot save them.
    [[nodiscard]] Result<void> save_song_info(usize index, const Track& edited);

    /// Sets the length of the transition, in milliseconds, and saves the settings.
    void set_transition_length(s64 ms);

    /// Sets the gap killer settings and saves them.
    void set_gap_killer(const GapSettings& gaps);

    /// Starts a segment of a number of minutes.
    void start_segment(int minutes);

    /// Opens the microphones and the headphones of the Live talk view. The status bar shows a problem.
    void connect_talk();

    /// Uses and saves the settings of the Live talk view, and opens its devices.
    void set_talk(const TalkSettings& talk);

    /// Runs the studio automation and updates the decks, the clocks and the tables.
    void tick();

    /// Sets the wall clock.
    void set_wall_clock(WallClock clock) { clock_ = std::move(clock); }

    /// Shows the states of the media server and the station server in the status bar.
    void set_link_states(const std::string& keep, const std::string& backline);

    /// Gives the rows of the queue table, for the tests.
    [[nodiscard]] const ui::StringTableModel& queue_rows() const noexcept { return *queue_model_; }

    /// Gives the rows of the library table, for the tests.
    [[nodiscard]] const ui::StringTableModel& library_rows() const noexcept { return *library_model_; }

    /// Gives the settings, for the tests.
    [[nodiscard]] const Settings& settings() const noexcept { return settings_; }

    /// Gives the header, for the tests.
    [[nodiscard]] const ui::Stack& header() const noexcept { return *header_; }

    /// Gives the text of the status bar, for the tests.
    [[nodiscard]] const std::string& status_text() const noexcept { return status_; }

protected:
    /// Adds the pages Live talk and Connections.
    [[nodiscard]] dc::app::SettingsPages settings_pages() override;

private:
    /// The widgets of one deck.
    struct DeckWidgets {
        ui::Label* state{nullptr};
        ui::Label* title{nullptr};
        ui::Label* artist{nullptr};
        ui::PositionBar* bar{nullptr};
        ui::Label* remaining{nullptr};
        ui::LevelMeter* meter{nullptr};
    };

    /// Fills the command table.
    void add_commands();
    /// Builds the menu bar.
    void build_menu();
    /// Builds the header: the word mark, the view tabs, the clocks and the Auto DJ switch.
    void build_header();
    /// Hides parts of the header that do not fit in the width of the window.
    void fit_header();
    /// Builds the movable panels and the views.
    void build_panels();
    /// What the contents of a panel do in a panel that is too small.
    enum class PanelBody {
        scrolls,  ///< They keep their height, and the panel scrolls.
        fills,    ///< They use the height of the panel. A table scrolls its own rows.
    };
    /// Gives a panel an empty column for its contents.
    [[nodiscard]] ui::Stack& panel_body(std::string_view id, PanelBody kind = PanelBody::scrolls, f32 gap = 8.0f);
    /// Builds the panel of deck A or B.
    void build_deck(std::string_view panel, DeckId deck);
    /// Builds the panel for the change to the next item.
    void build_next();
    /// Builds the panel of the carts.
    void build_carts();
    /// Builds the panel of the queue.
    void build_queue();
    /// Builds the panel of the library.
    void build_library();
    /// Builds the panel of the rotation.
    void build_auto_dj();
    /// Builds the panel of the transition editor.
    void build_transition();
    /// Builds the panel of the gap killer.
    void build_gaps();
    /// Shows the transition settings in the controls of the transition editor.
    void update_transition_editor();
    /// Builds a panel that a later milestone fills.
    void build_plan(std::string_view panel, const char* plan);
    /// Shows or hides the marks for the microphone and the delay in the header.
    void update_marks(s64 now);
    /// Updates the widgets of a deck.
    void update_deck(DeckId deck);
    /// Shows the file dialog that adds audio files to the library.
    void choose_library_files();
    /// Shows the file dialog that adds carts.
    void choose_carts();
    /// Removes the selected rows of the queue table from the queue.
    void remove_selected_from_queue();
    /// Fills the queue table from the studio.
    void refresh_queue();
    /// Fills the library table.
    void refresh_library();
    /// Shows a message in the status bar.
    void set_status(std::string text);
    /// Shows the result of an engine call that failed.
    void report(const Result<void>& result);
    /// Gives the wall clock in ms since 1970.
    [[nodiscard]] s64 now_ms() const;
    /// Sets the crossfade mode and saves the settings.
    void set_mode(CrossfadeMode mode);
    /// Saves the settings file. A failure shows in the status bar.
    void save();
    /// Makes a new resolver and link from the settings, and checks the servers again.
    void apply_connections();
    /// The body of the connection check thread.
    void check_main();
    /// Updates the studio at each tick of the window.
    void on_tick() override { tick(); }

    /// Gives the functions of the window that the panels of the Live talk view use.
    [[nodiscard]] LiveTalk::Host talk_host();
    /// Writes the faders of the talk mixer some time after the last move.
    void save_faders(s64 now);

    Studio& studio_;
    LiveDesk& desk_;
    LiveTalk live_talk_;
    s64 faders_moved_ms_{0};  ///< The time of the last move of a talk fader that is not in the settings file, or 0.
    SwitchResolver& resolver_;
    Catalog* catalog_{nullptr};
    Settings settings_;
    std::filesystem::path settings_file_;
    ClientFactory clients_;
    WallClock clock_;
    broadcast::SegmentTimer segment_;
    std::vector<Track> carts_;
    s64 queue_version_{-1};
    std::string status_;
    std::string links_;

    ui::Stack* header_{nullptr};
    ui::WordMark* word_mark_{nullptr};
    dc::app::PageTabs* tabs_{nullptr};
    dc::app::PanelView* panels_{nullptr};
    f32 fitted_width_{0};                           ///< The width of the window at the last fit_header.
    std::vector<dc::app::NamedView> fitted_views_;  ///< The views at the last fit_header, because the tabs show them.
    ui::Label* clock_label_{nullptr};
    ui::Label* hour_label_{nullptr};
    ui::Label* segment_label_{nullptr};
    ui::Label* next_label_{nullptr};
    ui::ToggleButton* auto_button_{nullptr};
    ui::ToggleButton* auto_view_button_{nullptr};
    ui::Label* on_air_label_{nullptr};
    ui::Label* mic_label_{nullptr};
    ui::Label* delay_label_{nullptr};
    std::array<DeckWidgets, 2> decks_{};
    ui::Label* aux_label_{nullptr};
    ui::ProgressBar* aux_bar_{nullptr};
    ui::Grid* cart_grid_{nullptr};
    ui::SegmentedControl* mode_control_{nullptr};
    ui::SegmentedControl* editor_mode_{nullptr};
    ui::Slider* length_slider_{nullptr};
    ui::Label* length_label_{nullptr};
    ui::CheckBox* outro_box_{nullptr};
    ui::CrossfadeCurve* curve_{nullptr};
    ui::CheckBox* gap_box_{nullptr};
    ui::Slider* gap_slider_{nullptr};
    ui::Label* gap_label_{nullptr};
    ui::LevelMeter* program_meter_{nullptr};
    std::shared_ptr<ui::StringTableModel> queue_model_;
    ui::Table* queue_table_{nullptr};
    std::shared_ptr<ui::StringTableModel> library_model_;
    ui::Table* library_table_{nullptr};
    ui::Label* auto_summary_{nullptr};
    ui::StatusBar* status_bar_{nullptr};

    // The connection checks run on their own thread, because a request can wait for seconds.
    std::mutex check_mutex_;
    std::condition_variable check_wake_;
    bool check_stop_{false};
    bool check_now_{true};
    Settings check_settings_;  // The copy of the settings that the check thread reads.
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>>(true);
    std::thread checker_;
};

}  // namespace dc::air::app
