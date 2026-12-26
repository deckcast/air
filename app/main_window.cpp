// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "main_window.hpp"

#include "connections_page.hpp"
#include "talk_page.hpp"

#include <deckcast/base/path.hpp>
#include <deckcast/base/text_format.hpp>
#include <deckcast/net/http.hpp>
#include <deckcast/ui/about.hpp>
#include <deckcast/ui/file_dialog.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace dc::air::app {

namespace {

/// The movable panels: the fixed id for the layout file, and the title.
const std::vector<dc::app::PanelName> kPanels{
    {"deck_a", "Deck A"},
    {"deck_b", "Deck B"},
    {"next", "Next item"},
    {"carts", "Aux deck (carts)"},
    {"queue", "Queue and requests"},
    {"library", "Library"},
    {"auto_dj", "Auto DJ"},
    {"transition", "Transition"},
    {"gaps", "Gap killer"},
    {"live_talk", "Talk mixer"},
    {"delay", "Broadcast delay"},
    {"guests", "Guests and calls"},
    {"vinyl", "Vinyl"},
};

/// Gives the views of the program with the places of their panels, in the order of the enum View.
std::vector<dc::app::NamedView> program_views() {
    return {
        {"Auto DJ",
         {"auto_dj", {{"auto_dj", {0, 0, 120, 44}}, {"transition", {0, 44, 60, 76}}, {"gaps", {60, 44, 60, 76}}}}},
        {"Requests and decks",
         {"requests_decks",
          {{"deck_a", {0, 0, 35, 52}},
           {"deck_b", {35, 0, 35, 52}},
           {"next", {0, 52, 70, 24}},
           {"carts", {0, 76, 70, 44}},
           {"queue", {70, 0, 50, 60}},
           {"library", {70, 60, 50, 60}}}}},
        {"Live talk",
         {"live_talk",
          {{"delay", {0, 0, 58, 30}},
           {"guests", {0, 30, 58, 52}},
           {"queue", {0, 82, 58, 38}},
           {"live_talk", {58, 0, 62, 54}},
           {"next", {58, 54, 62, 21}},
           {"carts", {58, 75, 62, 45}}}}},
        {"Vinyl", {"vinyl", {{"vinyl", {}}}}},
    };
}

/// The lengths in the menu Start a segment, in minutes.
constexpr std::array<int, 4> kSegmentMinutes{1, 2, 3, 5};

/// The time from the last move of a talk fader to the write of the settings file.
constexpr s64 kSaveFadersMs = 1000;

/// The time between two ticks of the window, in seconds.
constexpr f64 kTickSeconds = 1.0 / 30.0;

/// Gives a length for a table, or an empty text when the length is not known yet.
std::string length_text(const Track& t) {
    return t.duration_ms > 0 ? format_duration(t.play_ms()) : std::string();
}

/// Gives a time in seconds with two decimals, for example "4.25 s".
std::string seconds_text(s64 ms) {
    std::string hundredths = std::to_string((ms % 1000) / 10);
    hundredths.insert(0, 2 - hundredths.size(), '0');
    return std::to_string(ms / 1000) + "." + hundredths + " s";
}

/// Gives the text of a deck state.
const char* state_text(DeckState state, bool on_air) {
    if (on_air) {
        return "ON AIR";
    }
    switch (state) {
        case DeckState::empty: return "Empty";
        case DeckState::loading: return "Loading";
        case DeckState::ready: return "Cued";
        case DeckState::playing: return "Playing";
        case DeckState::paused: return "Paused";
    }
    return "";
}

}  // namespace

/// Builds the frame and the views, and starts the connection checks when the program has a network.
MainWindow::MainWindow(ui::Root& root, Studio& studio, LiveDesk& desk, SwitchResolver& resolver, Settings settings,
                       std::filesystem::path settings_file, Post post, ClientFactory clients)
    : dc::app::MainWindow(root, std::move(post)),
      studio_(studio),
      desk_(desk),
      live_talk_(desk, root, talk_host()),
      resolver_(resolver),
      settings_(std::move(settings)),
      settings_file_(std::move(settings_file)),
      clients_(std::move(clients)),
      clock_([] { return std::chrono::system_clock::now(); }) {
    studio_.set_crossfade(settings_.crossfade);
    studio_.set_duck_gain(settings_.duck_gain);
    studio_.set_gap_killer(settings_.gaps);
    studio_.rotation().set_weights(settings_.weights);
    studio_.rotation().set_rules(settings_.rules);
    const Result<void> talk = desk_.apply(settings_.talk, now_ms());

    add_commands();
    build_menu();
    build_header();
    build_panels();
    status_bar_ = &add_status_bar();
    start_ticks(kTickSeconds);
    set_link_states("Off", "Off");
    show_view(View::requests_decks);
    report(talk);
    refresh_library();
    refresh_queue();

    if (clients_) {
        check_settings_ = settings_;
        resolver_.replace(std::make_shared<KeepResolver>(settings_.keep, clients_()));
        checker_ = std::thread([this] { check_main(); });
    }
}

/// The constructor of LiveTalk calls none of them, so the window can make the panels before its other members.
LiveTalk::Host MainWindow::talk_host() {
    LiveTalk::Host host;
    host.now_ms = [this] { return now_ms(); };
    host.report = [this](const Result<void>& result) { report(result); };
    host.tell = [this](std::string text) { set_status(std::move(text)); };
    host.open_settings = [this] { static_cast<void>(show_settings(TalkPage::kName)); };
    host.changed = [this](const TalkSettings& talk) {
        settings_.talk = talk;
        faders_moved_ms_ = now_ms();
    };
    return host;
}

/// Stops the check thread. A result that it posts later sees that the window is gone.
MainWindow::~MainWindow() {
    alive_->store(false);
    if (faders_moved_ms_ != 0) {
        save();
    }
    {
        const std::lock_guard lock(check_mutex_);
        check_stop_ = true;
    }
    check_wake_.notify_all();
    if (checker_.joinable()) {
        checker_.join();
    }
}

/// Fills the command table. The menus and the shortcuts use it.
void MainWindow::add_commands() {
    add_app_commands("Quit", "DeckCast Air");
    add_command({.id = "file.add_files",
                 .label = "Add files to the library...",
                 .hot_key = "Ctrl+O",
                 .action = [this] { choose_library_files(); }})
        .add({.id = "file.add_carts", .label = "Add carts...", .action = [this] { choose_carts(); }})
        // Delete acts only in the queue table, so that a key press in a different table does not remove a queued item.
        .add({.id = "queue.remove",
              .label = "Remove from the queue",
              .hot_key = "Delete",
              .action = [this] { remove_selected_from_queue(); },
              .hot_key_if = [this] { return root_.focused() == queue_table_; }})
        .add({.id = "queue.clear",
              .label = "Clear the queue",
              .action =
                  [this] {
                      studio_.queue().clear();
                      refresh_queue();
                  }})
        .add({.id = "library.song_info",
              .label = "Song information...",
              .hot_key = "Ctrl+I",
              .action =
                  [this] {
                      if (const auto rows = library_table_->selected_rows(); !rows.empty()) {
                          show_song_info(rows.front());
                      }
                  }})
        .add({.id = "studio.start_next",
              .label = "Start next",
              .hot_key = "Ctrl+N",
              .action = [this] { report(studio_.start_next()); }})
        .add({.id = "studio.auto_dj",
              .label = "Auto DJ on or off",
              .hot_key = "Ctrl+D",
              .action = [this] { studio_.set_auto(!studio_.auto_dj()); }})
        .add({.id = "live.mic",
              .label = "Microphone on or off",
              .hot_key = "Ctrl+M",
              .action = [this] { live_talk_.toggle_mic(); },
              .checked = [this] { return desk_.mic_live(); }})
        .add({.id = "live.dump", .label = "Dump", .hot_key = "Ctrl+K", .action = [this] { live_talk_.dump(); }})
        .add({.id = "live.build_delay",
              .label = "Build the broadcast delay",
              .action = [this] { desk_.start_delay(now_ms()); }})
        .add({.id = "live.exit_delay",
              .label = "Exit the broadcast delay",
              .action = [this] { desk_.leave_delay(now_ms()); }})
        .add({.id = "live.connect", .label = "Connect the inputs again", .action = [this] { connect_talk(); }})
        .add({.id = "live.settings",
              .label = "Live talk settings...",
              .action = [this] { static_cast<void>(show_settings(TalkPage::kName)); }})
        .add({.id = "segment.stop", .label = "Stop the segment", .action = [this] { segment_.stop(); }})
        .add({.id = "tools.connections", .label = "Connections...", .action = [this] {
                  (void)show_settings(ConnectionsPage::kName);
              }});
    add_panel_commands(kPanels);
    for (const int minutes : kSegmentMinutes) {
        add_command({.id = "segment." + std::to_string(minutes),
                     .label = std::to_string(minutes) + (minutes == 1 ? " minute" : " minutes"),
                     .action = [this, minutes] { start_segment(minutes); }});
    }
    const auto add_transition = [this](const char* id, const char* label, CrossfadeMode mode) {
        add_command({.id = id,
                     .label = label,
                     .action = [this, mode] { set_mode(mode); },
                     .checked = [this, mode] { return settings_.crossfade.mode == mode; }});
    };
    add_transition("transition.cut", "Transition: Cut", CrossfadeMode::cut);
    add_transition("transition.linear", "Transition: Linear", CrossfadeMode::linear);
    add_transition("transition.smooth", "Transition: Smooth", CrossfadeMode::smooth);
}

/// Builds the menu bar from the command table.
void MainWindow::build_menu() {
    std::vector<dc::app::CommandMenuItem> views = view_menu();
    views.emplace_back("-");
    views.push_back(mode_menu());
    std::vector<dc::app::CommandMenuItem> segments;
    for (const int minutes : kSegmentMinutes) {
        segments.emplace_back("segment." + std::to_string(minutes));
    }
    add_menus({
        {"File", {"file.add_files", "file.add_carts", "-", "app.settings", "-", "app.exit"}},
        {"Edit", {"queue.remove", "queue.clear", "-", "library.song_info"}},
        {"View", std::move(views)},
        {"Studio",
         {"studio.start_next",
          "studio.auto_dj",
          "-",
          {"Start a segment", std::move(segments)},
          "segment.stop",
          "-",
          "transition.cut",
          "transition.linear",
          "transition.smooth"}},
        {"Live",
         {"live.mic", "live.dump", "-", "live.build_delay", "live.exit_delay", "-", "live.connect", "live.settings"}},
        {"Tools", {"tools.connections"}},
        {"Window", panel_menu(kPanels)},
        {"Help", {"app.about"}},
    });
}

/// Shows the file dialog that adds carts.
void MainWindow::choose_carts() {
    ui::FileDialogOptions o;
    o.title = "Add carts";
    o.multiple = true;
    ui::show_file_dialog(root_.context(), o, [this](ui::FileDialogResult r) {
        if (r.status != ui::FileDialogStatus::chosen) {
            return;
        }
        for (const auto& f : audio_files(r.paths)) {
            Track t = track_from_file(f);
            t.kind = TrackKind::jingle;
            carts_.push_back(std::move(t));
        }
        set_media(studio_.library(), carts_);
    });
}

/// Makes the header row.
void MainWindow::build_header() {
    auto& header = add_header();
    header_ = &header;
    word_mark_ = &header.emplace<ui::WordMark>("DeckCast Air", 24.0f);
    header.emplace<ui::Spacer>(0.0f).set_fixed_size({12, 0});
    tabs_ = &header.emplace<dc::app::PageTabs>(commands(), view_commands());
    use_navigation(*tabs_);
    header.emplace<ui::Spacer>();
    segment_label_ = &header.emplace<ui::Label>("No segment", ui::TextRole::value, ui::TextAlign::right);
    segment_label_->set_fixed_size({150, 0});
    hour_label_ = &header.emplace<ui::Label>("", ui::TextRole::caption, ui::TextAlign::right);
    hour_label_->set_fixed_size({110, 0});
    clock_label_ = &header.emplace<ui::Label>("00:00:00", ui::TextRole::display, ui::TextAlign::right);
    clock_label_->set_fixed_size({130, 0});
    auto_button_ = &header.emplace<ui::ToggleButton>("Auto DJ");
    auto_button_->set_tooltip("Ctrl+D");
    auto_button_->on_change([this](bool on) { studio_.set_auto(on); });
    // The two marks are empty and take no space when there is nothing to tell.
    delay_label_ = &header.emplace<ui::Label>("", ui::TextRole::value, ui::TextAlign::center);
    delay_label_->set_visible(false);
    mic_label_ = &header.emplace<ui::Label>("MIC LIVE", ui::TextRole::heading, ui::TextAlign::center);
    mic_label_->set_accent(true);
    mic_label_->set_visible(false);
    on_air_label_ = &header.emplace<ui::Label>("OFF AIR", ui::TextRole::heading, ui::TextAlign::center);
    on_air_label_->set_fixed_size({80, 0});
}

/// Hides the least important parts first, until the others fit. ON AIR and the clock always stay. The tabs go away only
/// when the user has many views. The menu and the hot keys still show each view then.
void MainWindow::fit_header() {
    const ui::Size size = root_.size();
    if (size.width == fitted_width_ && panels_->views() == fitted_views_) {
        return;
    }
    fitted_width_ = size.width;
    fitted_views_ = panels_->views();
    const std::array<ui::Widget*, 4> optional{hour_label_, word_mark_, segment_label_, tabs_};
    for (ui::Widget* w : optional) {
        w->set_visible(true);
    }
    for (ui::Widget* w : optional) {
        if (header_->measure(root_.context(), size).width <= size.width) {
            break;
        }
        w->set_visible(false);
    }
    relayout();
}

/// Makes the panels, fills them, and adds the views of the program.
void MainWindow::build_panels() {
    auto& frame = add_body<ui::Stack>(ui::Axis::vertical);
    frame.set_padding(ui::Insets{16, 4, 16, 8}).set_align(ui::Align::stretch);
    panels_ = &frame.emplace<dc::app::PanelView>();
    panels_->set_flex(1);
    for (const auto& panel : kPanels) {
        panels_->add_panel(panel.id, panel.title);
    }
    build_deck("deck_a", DeckId::a);
    build_deck("deck_b", DeckId::b);
    build_next();
    build_carts();
    build_queue();
    build_library();
    build_auto_dj();
    build_transition();
    build_gaps();
    live_talk_.build_delay(panel_body("delay"));
    live_talk_.build_mixer(panel_body("live_talk"));
    // The space on the right is for the scroll bar.
    live_talk_.build_guests(
        panel_body("guests", PanelBody::scrolls, 14.0f).set_padding(ui::Insets{0.0f, 0.0f, 14.0f, 0.0f}));
    live_talk_.rebuild();
    build_plan("vinyl",
               "Two DJ decks as in DeckCast Floor: spinning album art on the platters, scrolling waveforms, pitch "
               "and the crossfader, and DJ controller hardware. The on-air deck is protected from a bump of the "
               "jog wheel. Milestone 7 of the roadmap adds this view.");
    update_transition_editor();
    for (auto& view : program_views()) {
        panels_->add_view(std::move(view.name), view.layout);
    }
    use_panels(*panels_);
}

/// The panel itself has the space around the contents.
ui::Stack& MainWindow::panel_body(std::string_view id, PanelBody kind, f32 gap) {
    auto& panel = *panels_->panel(id);
    auto column = std::make_unique<ui::Stack>(ui::Axis::vertical, gap);
    column->set_align(ui::Align::stretch);
    if (kind == PanelBody::fills) {
        return panel.set_body(std::move(column));
    }
    return panel.set_body(std::make_unique<ui::ScrollView>()).set_content(std::move(column));
}

/// Makes the panel of one deck.
void MainWindow::build_deck(std::string_view panel, DeckId deck) {
    auto& body = panel_body(panel, PanelBody::scrolls, 6.0f);
    DeckWidgets& w = decks_[index_of(deck)];
    w.title = &body.emplace<ui::Label>("No item", ui::TextRole::heading);
    auto& details = body.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    w.artist = &details.emplace<ui::Label>("", ui::TextRole::caption);
    w.artist->set_flex(1);
    w.state = &details.emplace<ui::Label>("Empty", ui::TextRole::caption, ui::TextAlign::right);
    w.state->set_fixed_size({64, 0});
    w.bar = &body.emplace<ui::PositionBar>(0.0);
    auto& times = body.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    times.set_align(ui::Align::center);
    w.remaining = &times.emplace<ui::Label>("-0:00", ui::TextRole::display);
    times.emplace<ui::Spacer>();
    w.meter = &times.emplace<ui::LevelMeter>(2, 44.0f);
    w.meter->set_fixed_size({24, 44});
    auto& buttons = body.emplace<ui::Stack>(ui::Axis::horizontal, 6.0f);
    auto& play = buttons.emplace<ui::Button>("Play");
    play.on_click([this, deck] { report(studio_.play(deck)); });
    auto& pause = buttons.emplace<ui::Button>("Pause");
    pause.on_click([this, deck] { studio_.pause(deck); });
    auto& stop = buttons.emplace<ui::Button>("Stop");
    stop.on_click([this, deck] { studio_.stop(deck); });
    auto& eject = buttons.emplace<ui::Button>("Eject");
    eject.on_click([this, deck] { studio_.eject(deck); });
}

/// Makes the panel for the change to the next item: the transition, the time, the program meter and the button.
void MainWindow::build_next() {
    auto& transition = panel_body("next").emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    transition.set_align(ui::Align::center);
    transition.emplace<ui::Label>("Transition", ui::TextRole::caption);
    mode_control_ = &transition.emplace<ui::SegmentedControl>(std::vector<std::string>{"Cut", "Linear", "Smooth"},
                                                              static_cast<int>(settings_.crossfade.mode));
    mode_control_->on_change([this](int i) { set_mode(static_cast<CrossfadeMode>(i)); });
    next_label_ = &transition.emplace<ui::Label>("", ui::TextRole::value);
    next_label_->set_fixed_size({120, 0});
    transition.emplace<ui::Spacer>();
    program_meter_ = &transition.emplace<ui::LevelMeter>(2, 32.0f);
    program_meter_->set_fixed_size({24, 32});
    auto& next = transition.emplace<ui::Button>("Start next", ui::ButtonKind::primary);
    next.set_tooltip("Ctrl+N");
    next.on_click([this] { report(studio_.start_next()); });
}

/// Makes the panel of the aux deck with the cart pads.
void MainWindow::build_carts() {
    auto& aux_body = panel_body("carts");
    auto& aux_row = aux_body.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    aux_row.set_align(ui::Align::center);
    aux_label_ = &aux_row.emplace<ui::Label>("No cart", ui::TextRole::body);
    aux_label_->set_flex(1);
    auto& aux_stop = aux_row.emplace<ui::Button>("Stop cart");
    aux_stop.on_click([this] { studio_.stop(DeckId::aux); });
    aux_bar_ = &aux_body.emplace<ui::ProgressBar>(0.0f);
    cart_grid_ = &aux_body.emplace<ui::Grid>(4, 8.0f);
}

/// Makes the panel of the queue.
void MainWindow::build_queue() {
    auto& qbody = panel_body("queue", PanelBody::fills, 6.0f);
    queue_model_ = std::make_shared<ui::StringTableModel>();
    queue_table_ =
        &qbody.emplace<ui::Table>(std::vector<ui::Column>{{"Starts", 64, 0, ui::TextAlign::right, true, false},
                                                          {"Title", 120, 1, ui::TextAlign::left, false, false},
                                                          {"Artist", 100, 1, ui::TextAlign::left, false, false},
                                                          {"Length", 64, 0, ui::TextAlign::right, true, false},
                                                          {"Request", 110, 0, ui::TextAlign::left, false, false}},
                                  queue_model_);
    queue_table_->set_flex(1);
    auto& qbuttons = qbody.emplace<ui::Stack>(ui::Axis::horizontal, 6.0f);
    const auto move_selected = [this](int delta) {
        const auto rows = queue_table_->selected_rows();
        if (rows.size() != 1 || rows[0] >= studio_.queue().size()) {
            return;
        }
        const auto target = static_cast<s64>(rows[0]) + delta;
        if (target < 0 || target >= static_cast<s64>(studio_.queue().size())) {
            return;
        }
        studio_.queue().move(studio_.queue().items()[rows[0]].key, static_cast<usize>(target));
        refresh_queue();
        queue_table_->select(root_.context(), static_cast<usize>(target));
    };
    qbuttons.emplace<ui::Button>("Up").on_click([move_selected] { move_selected(-1); });
    qbuttons.emplace<ui::Button>("Down").on_click([move_selected] { move_selected(1); });
    qbuttons.emplace<ui::Button>("Remove").on_click([this] {
        const auto rows = queue_table_->selected_rows();
        if (rows.size() == 1 && rows[0] < studio_.queue().size()) {
            studio_.queue().remove(studio_.queue().items()[rows[0]].key);
            refresh_queue();
        }
    });
    qbuttons.emplace<ui::Button>("Clear").on_click([this] {
        studio_.queue().clear();
        refresh_queue();
    });
}

/// Makes the panel of the music library.
void MainWindow::build_library() {
    auto& lbody = panel_body("library", PanelBody::fills, 6.0f);
    library_model_ = std::make_shared<ui::StringTableModel>();
    library_table_ =
        &lbody.emplace<ui::Table>(std::vector<ui::Column>{{"Title", 120, 1, ui::TextAlign::left, false, false},
                                                          {"Artist", 100, 1, ui::TextAlign::left, false, false},
                                                          {"Category", 100, 0, ui::TextAlign::left, false, false},
                                                          {"Length", 64, 0, ui::TextAlign::right, true, false}},
                                  library_model_);
    library_table_->set_flex(1);
    library_table_->on_activate([this](usize row) { queue_library_item(row); });
    auto& lbuttons = lbody.emplace<ui::Stack>(ui::Axis::horizontal, 6.0f);
    lbuttons.emplace<ui::Button>("Add to queue").on_click([this] {
        for (const usize r : library_table_->selected_rows()) {
            queue_library_item(r);
        }
    });
    lbuttons.emplace<ui::Button>("Play next").on_click([this] {
        const auto rows = library_table_->selected_rows();
        for (auto it = rows.rbegin(); it != rows.rend(); ++it) {
            if (*it < studio_.library().size()) {
                studio_.queue().push_front(studio_.library()[*it]);
            }
        }
        refresh_queue();
    });
    lbuttons.emplace<ui::Button>("Edit...").on_click([this] {
        const auto rows = library_table_->selected_rows();
        if (!rows.empty()) {
            show_song_info(rows.front());
        }
    });
    lbuttons.emplace<ui::Spacer>();
    lbuttons.emplace<ui::Button>("Add files...").on_click([this] { choose_library_files(); });
}

/// Makes the panel of the rotation: the switch, the state and a note about the rules.
void MainWindow::build_auto_dj() {
    auto& page = panel_body("auto_dj");
    auto& row = page.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    row.set_align(ui::Align::center);
    auto_view_button_ = &row.emplace<ui::ToggleButton>("Auto DJ");
    auto_view_button_->on_change([this](bool on) { studio_.set_auto(on); });
    auto& next = row.emplace<ui::Button>("Start next", ui::ButtonKind::primary);
    next.on_click([this] { report(studio_.start_next()); });
    auto_summary_ = &page.emplace<ui::Label>("", ui::TextRole::body);
    auto_summary_->set_wrap(true);
    auto& note = page.emplace<ui::Label>(
        "Auto DJ plays the queue first. When the queue is empty, it picks a song from the library: a weighted "
        "random category that has a song that obeys the separation rules, then the song in it that played least "
        "recently. Edit the weights and the rules in the settings file for now. The clockwheel editor and the "
        "schedule come in milestone 5.",
        ui::TextRole::caption);
    note.set_wrap(true);
}

/// Makes the transition editor: the mode, the length, the outro markers and the curve.
void MainWindow::build_transition() {
    auto& tbody = panel_body("transition");
    editor_mode_ = &tbody.emplace<ui::SegmentedControl>(std::vector<std::string>{"Cut", "Linear", "Smooth"},
                                                        static_cast<int>(settings_.crossfade.mode));
    editor_mode_->on_change([this](int i) { set_mode(static_cast<CrossfadeMode>(i)); });
    auto& length_row = tbody.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    length_row.set_align(ui::Align::center);
    length_row.emplace<ui::Label>("Length", ui::TextRole::caption);
    length_slider_ = &length_row.emplace<ui::Slider>(0.0f);
    length_slider_->set_flex(1);
    length_slider_->set_step(1.0f / 60.0f);
    length_slider_->on_change([this](f32 v) {
        // 0 to 15 s in steps of 250 ms.
        set_transition_length(static_cast<s64>(std::lround(v * 60.0f)) * 250);
    });
    length_label_ = &length_row.emplace<ui::Label>("", ui::TextRole::value);
    length_label_->set_fixed_size({64, 0});
    outro_box_ =
        &tbody.emplace<ui::CheckBox>("Start the next item at the outro marker", settings_.crossfade.use_outro_markers);
    outro_box_->on_change([this](bool on) {
        settings_.crossfade.use_outro_markers = on;
        studio_.set_crossfade(settings_.crossfade);
        save();
    });
    curve_ = &tbody.emplace<ui::CrossfadeCurve>();
    curve_->set_labels("On air", "Next");
}

/// Makes the panel of the gap killer: the switch and the level of silence.
void MainWindow::build_gaps() {
    auto& gbody = panel_body("gaps");
    gap_box_ = &gbody.emplace<ui::CheckBox>("Remove the silence at the start and the end", settings_.gaps.enabled);
    gap_box_->on_change([this](bool on) {
        GapSettings g = settings_.gaps;
        g.enabled = on;
        set_gap_killer(g);
    });
    auto& level_row = gbody.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    level_row.set_align(ui::Align::center);
    level_row.emplace<ui::Label>("Silence below", ui::TextRole::caption);
    gap_slider_ = &level_row.emplace<ui::Slider>(0.0f);
    gap_slider_->set_flex(1);
    gap_slider_->set_step(1.0f / 48.0f);
    gap_slider_->on_change([this](f32 v) {
        // -72 dBFS to -24 dBFS in steps of 1 dB.
        GapSettings g = settings_.gaps;
        g.threshold_db = -72.0f + std::round(v * 48.0f);
        set_gap_killer(g);
    });
    gap_label_ = &level_row.emplace<ui::Label>("", ui::TextRole::value);
    gap_label_->set_fixed_size({72, 0});
    auto& gap_note = gbody.emplace<ui::Label>(
        "Air reads the first " + std::to_string(settings_.gaps.max_lead_ms / 1000) + " seconds and the last " +
            std::to_string(settings_.gaps.max_tail_ms / 1000) +
            " seconds of each item when it loads the item, and sets the cue in and the cue out at the first and the "
            "last sound. A marker that you set in the song information stays.",
        ui::TextRole::caption);
    gap_note.set_wrap(true);
}

/// Copies the settings into the controls, without a call to their change functions.
void MainWindow::update_transition_editor() {
    const auto& x = settings_.crossfade;
    editor_mode_->set_selected(static_cast<int>(x.mode));
    length_slider_->set_value(static_cast<f32>(x.duration_ms) / 15000.0f);
    length_label_->set_text(x.mode == CrossfadeMode::cut ? "Cut" : seconds_text(x.duration_ms));
    outro_box_->set_checked(x.use_outro_markers);
    curve_->set_shape(x.mode == CrossfadeMode::cut      ? ui::CrossfadeShape::fast_cut
                      : x.mode == CrossfadeMode::linear ? ui::CrossfadeShape::linear
                                                        : ui::CrossfadeShape::smooth);
    gap_box_->set_checked(settings_.gaps.enabled);
    gap_slider_->set_value((settings_.gaps.threshold_db + 72.0f) / 48.0f);
    gap_label_->set_text(std::to_string(static_cast<int>(std::lround(settings_.gaps.threshold_db))) + " dB");
    root_.context().invalidate();
}

/// Changes the length in the studio and the settings file.
void MainWindow::set_transition_length(s64 ms) {
    settings_.crossfade.duration_ms = std::clamp<s64>(ms, 0, 15000);
    studio_.set_crossfade(settings_.crossfade);
    update_transition_editor();
    save();
}

/// Changes the gap killer of the studio and the settings file. The next load uses the settings.
void MainWindow::set_gap_killer(const GapSettings& gaps) {
    settings_.gaps = gaps;
    studio_.set_gap_killer(gaps);
    update_transition_editor();
    save();
}

/// Fills the panel with the text of the plan.
void MainWindow::build_plan(std::string_view panel, const char* plan) {
    dc::app::fill_plan_page(panel_body(panel), panels_->panel(panel)->title(), plan,
                            "This view is not ready. See docs/roadmap.md for the plan.");
}

/// Finds the view by its id, because the user can move and delete views.
void MainWindow::show_view(View view) {
    const std::string id = program_views().at(static_cast<usize>(view)).layout.id();
    const auto& views = panels_->views();
    const auto found = std::ranges::find(views, id, [](const auto& v) { return v.layout.id(); });
    if (found != views.end()) {
        show_page(static_cast<usize>(found - views.begin()));
    }
}

/// Gives the fixed id, for example "requests_decks".
const std::string& MainWindow::view_id() const {
    return panels_->layout().id();
}

/// Reads the tracks of the catalog into the studio. A catalog with no tracks keeps the library of the studio.
void MainWindow::set_catalog(Catalog* catalog) {
    catalog_ = catalog;
    if (catalog_ == nullptr) {
        return;
    }
    auto tracks = catalog_->tracks();
    if (!tracks.ok()) {
        set_status("The music library could not be read: " + tracks.error().message);
        return;
    }
    const usize count = tracks.value().size();
    if (count > 0) {
        studio_.set_library(std::move(tracks).value());
        refresh_library();
    }
    // Air's own plays fill the history of the rotation, so that the separation rules continue after a
    // restart. The plays of the other programs have no effect on Auto DJ.
    const s64 window = studio_.rotation().rules().longest_ms();
    if (auto plays = catalog_->plays_since(now_ms() - window); plays.ok()) {
        for (const auto& p : plays.value()) {
            studio_.rotation().record({static_cast<broadcast::MediaId>(p.track_id), p.artist, p.title, p.album, {}},
                                      p.played_at_ms);
        }
    } else {
        set_status("Air's play log could not be read: " + plays.error().message);
        return;
    }
    set_status("Music library " + catalog_->name() + ": " + std::to_string(count) + " items.");
}

/// Adds the audio files of the paths to the library of the studio, and to the catalog when there is one.
void MainWindow::add_to_library(const std::vector<std::filesystem::path>& paths) {
    auto library = studio_.library();
    const auto files = audio_files(paths);
    usize failed = 0;
    for (const auto& f : files) {
        if (catalog_ == nullptr) {
            library.push_back(track_from_file(f));
            continue;
        }
        auto added = catalog_->add_file(f);
        if (!added.ok()) {
            ++failed;
            continue;
        }
        Track t = std::move(added).value();
        const auto same = std::find_if(library.begin(), library.end(), [&t](const Track& x) { return x.id == t.id; });
        if (same != library.end()) {
            *same = std::move(t);
        } else {
            library.push_back(std::move(t));
        }
    }
    studio_.set_library(std::move(library));
    refresh_library();
    set_status("Added " + std::to_string(files.size() - failed) + " files to the library." +
               (failed > 0 ? " " + std::to_string(failed) + " files could not be read." : std::string()));
}

/// Shows the tags, the category and the four markers of the item in text fields. Save checks and writes them.
void MainWindow::show_song_info(usize index) {
    if (index >= studio_.library().size()) {
        return;
    }
    const Track track = studio_.library()[index];
    struct Fields {
        ui::TextField* title;
        ui::TextField* artist;
        ui::TextField* album;
        ui::TextField* category;
        ui::TextField* cue_in;
        ui::TextField* intro;
        ui::TextField* outro;
        ui::TextField* cue_out;
    };
    auto fields = std::make_shared<Fields>();
    auto dialog = std::make_unique<dc::app::FormDialog>("Song information");
    auto& form = dialog->form();
    fields->title = &form.add_text("Title", track.title, "Title");
    fields->artist = &form.add_text("Artist", track.artist, "Artist");
    fields->album = &form.add_text("Album", track.album, "Album");
    fields->category = &form.add_text("Category", track.category, "For example Power or Recurrent");
    form.add_heading("Markers, in seconds from the start of the file");
    fields->cue_in = &form.add_text("Cue in", marker_text(track.cue_in_ms), "Start of the file");
    fields->intro = &form.add_text("Intro ends", marker_text(track.intro_ms), "No intro");
    fields->outro = &form.add_text("Outro", marker_text(track.outro_ms), "Not set");
    fields->cue_out = &form.add_text("Cue out", marker_text(track.cue_out_ms), "End of the file");
    form.add_note("Length of the file: " +
                  (track.duration_ms > 0 ? format_duration(track.duration_ms) : std::string("not known")) +
                  (catalog_ != nullptr && track.id != 0 ? ". Save writes the shared music library."
                                                        : ". This item is not in the shared music library."));
    dialog->on_save([this, index, track, fields]() -> std::string {
        Track edited = track;
        edited.title = fields->title->text();
        edited.artist = fields->artist->text();
        edited.album = fields->album->text();
        edited.category = fields->category->text();
        const auto cue_in = parse_marker(fields->cue_in->text());
        const auto intro = parse_marker(fields->intro->text());
        const auto outro = parse_marker(fields->outro->text());
        const auto cue_out = parse_marker(fields->cue_out->text());
        if (!cue_in || !intro || !outro || !cue_out) {
            return "A marker is not a time. Type seconds, for example 12.5 or 1:02.25.";
        }
        edited.cue_in_ms = *cue_in;
        edited.intro_ms = *intro;
        edited.outro_ms = *outro;
        edited.cue_out_ms = *cue_out;
        if (auto r = save_song_info(index, edited); !r.ok()) {
            return r.error().message;
        }
        set_status("Saved the song information of " + edited.title + ".");
        return {};
    });
    ui::Dialog::show(root_.context(), std::move(dialog));
}

/// Checks the markers, writes the catalog first, then changes the studio library and the queue.
Result<void> MainWindow::save_song_info(usize index, const Track& edited) {
    if (index >= studio_.library().size()) {
        return Error{ErrorCode::not_found, "The library does not have this item."};
    }
    if (const std::string problem = check_markers(edited); !problem.empty()) {
        return Error{ErrorCode::invalid_argument, problem};
    }
    if (catalog_ != nullptr && edited.id != 0) {
        if (auto r = catalog_->save(edited); !r.ok()) {
            return r;
        }
    }
    auto library = studio_.library();
    library[index] = edited;
    studio_.set_library(std::move(library));
    studio_.queue().update_track(edited);
    refresh_library();
    queue_version_ = -1;
    refresh_queue();
    return {};
}

/// Replaces the library and rebuilds the cart pads.
void MainWindow::set_media(std::vector<Track> library, std::vector<Track> carts) {
    studio_.set_library(std::move(library));
    carts_ = std::move(carts);
    cart_grid_->clear_children();
    for (usize i = 0; i < carts_.size(); ++i) {
        auto& pad = cart_grid_->emplace<ui::Pad>(carts_[i].title, length_text(carts_[i]));
        pad.on_click([this, i] { report(studio_.play_cart(carts_[i])); });
    }
    refresh_library();
    relayout();
}

/// Copies the library item to the end of the queue.
void MainWindow::queue_library_item(usize index) {
    if (index < studio_.library().size()) {
        studio_.queue().push_back(studio_.library()[index]);
        refresh_queue();
    }
}

/// Starts the timer with the length.
void MainWindow::start_segment(int minutes) {
    segment_.start(std::to_string(minutes) + " min segment", minutes * 60000LL, now_ms());
}

/// The desk shows the problem of each input in the view too.
void MainWindow::connect_talk() {
    report(desk_.connect());
    live_talk_.update();
}

/// The desk refuses new inputs while a channel is on air.
void MainWindow::set_talk(const TalkSettings& talk) {
    if (const auto applied = desk_.apply(talk, now_ms()); !applied.ok()) {
        report(applied);
        return;
    }
    settings_.talk = desk_.settings();
    save();
    live_talk_.rebuild();
    connect_talk();
    relayout();
}

/// A drag of a fader makes many changes, and one write is sufficient.
void MainWindow::save_faders(s64 now) {
    if (faders_moved_ms_ != 0 && now - faders_moved_ms_ >= kSaveFadersMs) {
        faders_moved_ms_ = 0;
        save();
    }
}

/// Runs the automation and updates all values that change with time.
void MainWindow::tick() {
    fit_header();
    const s64 now = now_ms();
    studio_.tick(now);
    for (auto& m : studio_.take_messages()) {
        set_status(std::move(m));
    }
    for (const auto& played : studio_.take_played()) {
        if (catalog_ != nullptr) {
            if (auto logged = catalog_->record_play(played, now); !logged.ok()) {
                set_status(logged.error().message);
            }
        }
    }
    for (const std::string& name : desk_.advance(now)) {
        set_status(name + " lost the connection and is off air.");
    }
    live_talk_.update();
    save_faders(now);
    const s64 day = broadcast::local_ms_of_day(clock_());
    clock_label_->set_text(broadcast::format_clock(day));
    hour_label_->set_text("Top of hour " + format_duration(broadcast::ms_to_top_of_hour(day)));
    if (segment_.running()) {
        const s64 left = segment_.remaining_ms(now);
        segment_label_->set_text((left < 0 ? "Over " : "Segment ") + format_duration(left < 0 ? -left : left));
    } else {
        segment_label_->set_text("No segment");
    }
    auto_button_->set_on(studio_.auto_dj());
    auto_view_button_->set_on(studio_.auto_dj());
    on_air_label_->set_text(studio_.on_air() && studio_.view(*studio_.on_air()).on_air ? "ON AIR" : "OFF AIR");
    update_marks(now);
    update_deck(DeckId::a);
    update_deck(DeckId::b);
    const DeckView aux = studio_.view(DeckId::aux);
    aux_label_->set_text(aux.track ? aux.track->title + "  " + format_duration(-aux.remaining_ms) : "No cart");
    aux_bar_->set_progress(aux.track && aux.track->play_ms() > 0
                               ? static_cast<f32>(aux.position_ms - aux.track->cue_in_ms) /
                                     static_cast<f32>(aux.track->play_ms())
                               : 0.0f);
    const s64 to_next = studio_.ms_to_next();
    next_label_->set_text(to_next > 0 ? "Next in " + format_duration(to_next) : "");
    program_meter_->set_peak(0, studio_.bus().program_level(0));
    program_meter_->set_peak(1, studio_.bus().program_level(1));
    auto_summary_->set_text(std::string(studio_.auto_dj() ? "Auto DJ is on. " : "Auto DJ is off. ") +
                            "Transition: " + std::string(to_string(studio_.crossfade().mode)) + ", " +
                            format_duration(studio_.crossfade().duration_ms) +
                            ". Library: " + std::to_string(studio_.library().size()) +
                            " items. Queue: " + std::to_string(studio_.queue().size()) + " items.");
    refresh_queue();
    root_.context().invalidate();
}

/// Fits the header again when a mark appears or goes away.
void MainWindow::update_marks(s64 now) {
    const s64 depth = desk_.delay().depth_ms(now);
    const bool mic = desk_.mic_live();
    if (mic != mic_label_->visible() || (depth > 0) != delay_label_->visible()) {
        mic_label_->set_visible(mic);
        delay_label_->set_visible(depth > 0);
        fitted_width_ = 0;
        fit_header();
    }
    if (depth > 0) {
        delay_label_->set_text("Delay " + std::to_string((depth + 500) / 1000) + " s");
    }
}

/// Reads the deck view of the studio.
void MainWindow::update_deck(DeckId deck) {
    const DeckView v = studio_.view(deck);
    DeckWidgets& w = decks_[index_of(deck)];
    w.state->set_text(state_text(v.state, v.on_air));
    w.title->set_text(v.track ? v.track->title : std::string("No item"));
    w.artist->set_text(v.track ? v.track->artist : std::string());
    w.bar->set_duration(v.track ? static_cast<f64>(v.track->duration_ms) / 1000.0 : 0.0);
    w.bar->set_position(static_cast<f64>(v.position_ms) / 1000.0);
    w.remaining->set_text(format_duration(-v.remaining_ms));
    w.meter->set_peak(0, v.level_left);
    w.meter->set_peak(1, v.level_right);
}

/// Fills the queue rows when the queue changed. The start times change each second, so they update too.
void MainWindow::refresh_queue() {
    const auto& items = studio_.queue().items();
    // The queue starts after the item that is cued on the other deck, when there is one.
    s64 first = studio_.ms_to_next();
    if (const auto air = studio_.on_air()) {
        const DeckView cued = studio_.view(*air == DeckId::a ? DeckId::b : DeckId::a);
        if (cued.track && !cued.on_air && cued.state != DeckState::playing) {
            first += transition_start_ms(*cued.track, studio_.crossfade()) - cued.track->cue_in_ms;
        }
    }
    const auto starts = studio_.queue().start_times_ms(first, studio_.crossfade());
    std::vector<std::vector<std::string>> rows;
    rows.reserve(items.size());
    for (usize i = 0; i < items.size(); ++i) {
        const Track& t = items[i].track;
        rows.push_back({format_duration(starts[i]), t.title, t.artist, length_text(t),
                        t.request ? (t.requested_by.empty() ? std::string("Yes") : t.requested_by) : std::string()});
    }
    s64 version = static_cast<s64>(items.size());
    for (const auto& i : items) {
        version = version * 31 + static_cast<s64>(i.key);
    }
    const bool changed = version != queue_version_;
    queue_model_->set_rows(std::move(rows));
    if (changed) {
        queue_version_ = version;
        queue_table_->rows_changed(root_.context());
    }
}

/// Fills the library rows.
void MainWindow::refresh_library() {
    std::vector<std::vector<std::string>> rows;
    for (const auto& t : studio_.library()) {
        rows.push_back({t.title, t.artist, t.category, length_text(t)});
    }
    library_model_->set_rows(std::move(rows));
    library_table_->rows_changed(root_.context());
}

/// Keeps the message and shows it with the link states.
void MainWindow::set_status(std::string text) {
    status_ = std::move(text);
    status_bar_->set_left(status_);
}

/// Shows the message of an error.
void MainWindow::report(const Result<void>& result) {
    if (!result.ok()) {
        set_status(result.error().message);
    }
}

/// Shows the two link states on the right of the status bar.
void MainWindow::set_link_states(const std::string& keep, const std::string& backline) {
    links_ = "Media server: " + keep + "   Station server: " + backline;
    status_bar_->set_right(links_);
}

/// Converts the wall clock.
s64 MainWindow::now_ms() const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(clock_().time_since_epoch()).count();
}

/// Changes the mode of the studio, the control and the settings file.
void MainWindow::set_mode(CrossfadeMode mode) {
    settings_.crossfade.mode = mode;
    studio_.set_crossfade(settings_.crossfade);
    mode_control_->set_selected(static_cast<int>(mode));
    update_transition_editor();
    save();
}

/// Writes the settings file, when the window has one.
void MainWindow::save() {
    if (settings_file_.empty()) {
        return;
    }
    if (auto r = save_settings(settings_, settings_file_); !r.ok()) {
        set_status(r.error().message);
    }
}

/// The inputs of the talk mixer come first, because a presenter changes them more often.
dc::app::SettingsPages MainWindow::settings_pages() {
    dc::app::SettingsPages pages;
    pages.push_back(std::make_unique<TalkPage>(
        desk_.settings(), talk_devices(),
        [this](const TalkSettings& talk) {
            const auto possible = desk_.can_apply(talk);
            return possible.ok() ? std::string() : possible.error().message;
        },
        [this](const TalkSettings& talk) {
            if (talk != desk_.settings()) {
                set_talk(talk);
            }
        }));
    pages.push_back(std::make_unique<ConnectionsPage>(settings_.keep, settings_.backline, [this] {
        save();
        apply_connections();
    }));
    return pages;
}

/// Gives the resolver a new Keep client, and wakes the check thread.
void MainWindow::apply_connections() {
    auto client = clients_ ? clients_() : nullptr;
    resolver_.replace(std::make_shared<KeepResolver>(settings_.keep, client));
    {
        const std::lock_guard lock(check_mutex_);
        check_settings_ = settings_;
        check_now_ = true;
    }
    check_wake_.notify_all();
}

/// Checks the two servers each 30 seconds, or at once after a change of the settings, and posts the states.
void MainWindow::check_main() {
    std::unique_lock lock(check_mutex_);
    for (;;) {
        check_wake_.wait_for(lock, std::chrono::seconds(30), [this] { return check_stop_ || check_now_; });
        if (check_stop_) {
            return;
        }
        check_now_ = false;
        const Settings settings = check_settings_;
        lock.unlock();
        auto client = clients_();
        KeepLink keep(settings.keep, client);
        const client::LinkState keep_state = keep.check();
        BacklineLink backline(settings.backline, client);
        std::string keep_text =
            keep_state == client::LinkState::online ? keep.message() : std::string(to_string(keep_state));
        std::string backline_text = std::string(to_string(backline.check()));
        post_([this, alive = alive_, keep_text, backline_text] {
            if (alive->load()) {
                set_link_states(keep_text, backline_text);
            }
        });
        lock.lock();
    }
}

/// Shows the file dialog that adds audio files to the library.
void MainWindow::choose_library_files() {
    ui::FileDialogOptions o;
    o.title = "Add to the library";
    o.multiple = true;
    o.filters = {{"Audio", {"*.mp3", "*.flac", "*.wav", "*.ogg", "*.opus", "*.m4a", "*.aac", "*.aif", "*.aiff"}}};
    ui::show_file_dialog(root_.context(), o, [this](ui::FileDialogResult r) {
        if (r.status == ui::FileDialogStatus::chosen) {
            add_to_library(r.paths);
        }
    });
}

/// Removes the selected rows of the queue table from the queue.
void MainWindow::remove_selected_from_queue() {
    // Get all keys first, because each removal moves the rows below it.
    const auto& items = studio_.queue().items();
    std::vector<u64> keys;
    for (const usize r : queue_table_->selected_rows()) {
        if (r < items.size()) {
            keys.push_back(items[r].key);
        }
    }
    for (const u64 k : keys) {
        studio_.queue().remove(k);
    }
    refresh_queue();
}

}  // namespace dc::air::app
