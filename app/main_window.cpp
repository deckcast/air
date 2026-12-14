// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "main_window.hpp"

#include <deckcast/base/path.hpp>
#include <deckcast/net/http.hpp>
#include <deckcast/ui/about.hpp>
#include <deckcast/ui/file_dialog.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace dc::air::app {

namespace {

/// The views in the order of the tabs.
constexpr std::array<View, kViewCount> kViews{View::auto_dj, View::requests_decks, View::live_talk, View::vinyl};

/// The time between two ticks of the window, in seconds.
constexpr f64 kTickSeconds = 1.0 / 30.0;

/// The outer column. It runs the window tick and gives the keys that no widget used to the window.
class Frame final : public ui::Stack {
public:
    /// Makes the column. The window must live longer than the frame.
    explicit Frame(MainWindow& window) : ui::Stack(ui::Axis::vertical, 0.0f), window_(window) {}

protected:
    /// Runs the window tick and asks for the next one.
    bool on_tick(ui::Context& ctx) override {
        window_.tick();
        ctx.request_tick_at(ctx.now() + kTickSeconds);
        ui::Stack::on_tick(ctx);
        return true;
    }

    /// Gives the key to the window.
    bool on_key(ui::Context& /*ctx*/, const ui::KeyEvent& event) override { return window_.handle_key(event); }

private:
    MainWindow& window_;
};

/// Gives a menu item that calls an action.
ui::MenuItem command(std::string text, std::function<void()> action, std::string shortcut = {}) {
    return ui::MenuItem(std::move(text), std::move(action), std::move(shortcut));
}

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

/// Gives the name of a deck.
const char* deck_name(DeckId deck) {
    switch (deck) {
        case DeckId::a: return "Deck A";
        case DeckId::b: return "Deck B";
        case DeckId::aux: return "Aux (carts)";
    }
    return "";
}

}  // namespace

/// Gives the name of the tab.
std::string_view view_name(View view) noexcept {
    switch (view) {
        case View::auto_dj: return "Auto DJ";
        case View::requests_decks: return "Requests and decks";
        case View::live_talk: return "Live talk";
        case View::vinyl: return "Vinyl";
    }
    return "";
}

/// Builds the frame and the views, and starts the connection checks when the program has a network.
MainWindow::MainWindow(ui::Root& root, Studio& studio, SwitchResolver& resolver, Settings settings,
                       std::filesystem::path settings_file, Post post, ClientFactory clients)
    : root_(root),
      studio_(studio),
      resolver_(resolver),
      settings_(std::move(settings)),
      settings_file_(std::move(settings_file)),
      post_(std::move(post)),
      clients_(std::move(clients)),
      clock_([] { return std::chrono::system_clock::now(); }) {
    studio_.set_crossfade(settings_.crossfade);
    studio_.set_duck_gain(settings_.duck_gain);
    studio_.set_gap_killer(settings_.gaps);
    studio_.rotation().set_weights(settings_.weights);
    studio_.rotation().set_rules(settings_.rules);

    auto& frame = root_.set_content(std::make_unique<Frame>(*this));
    frame.set_align(ui::Align::stretch);
    build_menu(frame);
    build_header(frame);

    auto& body = frame.emplace<ui::Stack>(ui::Axis::vertical, 12.0f);
    body.set_padding(ui::Insets{16, 4, 16, 8}).set_align(ui::Align::stretch);
    body.set_flex(1);
    for (usize i = 0; i < kViewCount; ++i) {
        auto& page = body.emplace<ui::Stack>(ui::Axis::vertical, 12.0f);
        page.set_align(ui::Align::stretch);
        page.set_flex(1);
        pages_[i] = &page;
    }
    build_auto_dj(*pages_[0]);
    build_requests_decks(*pages_[1]);
    build_plan(*pages_[2], View::live_talk,
               "The microphone channel with its processing, the talk-over and the profanity delay, remote guests "
               "from a browser link with a waiting room, and phone calls that you record while the music plays "
               "and then play back as if they were live. Milestone 4 of the roadmap adds this view.");
    build_plan(*pages_[3], View::vinyl,
               "Two DJ decks as in DeckCast Floor: spinning album art on the platters, scrolling waveforms, pitch "
               "and the crossfader, and DJ controller hardware. The on-air deck is protected from a bump of the "
               "jog wheel. Milestone 7 of the roadmap adds this view.");

    status_bar_ = &frame.emplace<ui::StatusBar>("Ready", "");
    set_link_states("Off", "Off");
    show_view(View::requests_decks);
    refresh_library();
    refresh_queue();

    if (clients_) {
        check_settings_ = settings_;
        resolver_.replace(std::make_shared<KeepResolver>(settings_.keep, clients_()));
        checker_ = std::thread([this] { check_main(); });
    }
}

/// Stops the check thread. A result that it posts later sees that the window is gone.
MainWindow::~MainWindow() {
    alive_->store(false);
    {
        const std::lock_guard lock(check_mutex_);
        check_stop_ = true;
    }
    check_wake_.notify_all();
    if (checker_.joinable()) {
        checker_.join();
    }
}

/// Makes the File, Edit, View, Studio, Tools and Help menus.
void MainWindow::build_menu(ui::Stack& frame) {
    std::vector<ui::MenuTitle> menus;
    menus.emplace_back("File", std::vector<ui::MenuItem>{
                                   command(
                                       "Add files to the library...",
                                       [this] {
                                           ui::FileDialogOptions o;
                                           o.title = "Add to the library";
                                           o.multiple = true;
                                           o.filters = {{"Audio",
                                                         {"*.mp3", "*.flac", "*.wav", "*.ogg", "*.opus", "*.m4a",
                                                          "*.aac", "*.aif", "*.aiff"}}};
                                           ui::show_file_dialog(root_.context(), o, [this](ui::FileDialogResult r) {
                                               if (r.status == ui::FileDialogStatus::chosen) {
                                                   add_to_library(r.paths);
                                               }
                                           });
                                       },
                                       "Ctrl+O"),
                                   command("Add carts...",
                                           [this] {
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
                                           }),
                                   ui::MenuItem::separator(),
                                   command(
                                       "Quit",
                                       [this] {
                                           if (quit_) {
                                               quit_();
                                           }
                                       },
                                       "Ctrl+Q"),
                               });
    menus.emplace_back("Edit", std::vector<ui::MenuItem>{
                                   command(
                                       "Remove from the queue",
                                       [this] {
                                           const auto rows = queue_table_->selected_rows();
                                           const auto& items = studio_.queue().items();
                                           std::vector<u64> keys;
                                           for (const usize r : rows) {
                                               if (r < items.size()) {
                                                   keys.push_back(items[r].key);
                                               }
                                           }
                                           for (const u64 k : keys) {
                                               studio_.queue().remove(k);
                                           }
                                           refresh_queue();
                                       },
                                       "Delete"),
                                   command("Clear the queue",
                                           [this] {
                                               studio_.queue().clear();
                                               refresh_queue();
                                           }),
                                   ui::MenuItem::separator(),
                                   command(
                                       "Song information...",
                                       [this] {
                                           const auto rows = library_table_->selected_rows();
                                           if (!rows.empty()) {
                                               show_song_info(rows.front());
                                           }
                                       },
                                       "Ctrl+I"),
                               });
    std::vector<ui::MenuItem> view;
    for (usize i = 0; i < kViewCount; ++i) {
        const View v = kViews[i];
        view.push_back(
            command(std::string(view_name(v)), [this, v] { show_view(v); }, "Ctrl+" + std::to_string(i + 1)));
    }
    menus.emplace_back("View", std::move(view));
    menus.emplace_back("Studio",
                       std::vector<ui::MenuItem>{
                           command(
                               "Start next", [this] { report(studio_.start_next()); }, "Ctrl+N"),
                           command(
                               "Auto DJ on or off", [this] { studio_.set_auto(!studio_.auto_dj()); }, "Ctrl+D"),
                           ui::MenuItem::separator(),
                           ui::MenuItem("Start a segment",
                                        std::vector<ui::MenuItem>{
                                            command("1 minute", [this] { start_segment(1); }),
                                            command("2 minutes", [this] { start_segment(2); }),
                                            command("3 minutes", [this] { start_segment(3); }),
                                            command("5 minutes", [this] { start_segment(5); }),
                                        }),
                           command("Stop the segment", [this] { segment_.stop(); }),
                           ui::MenuItem::separator(),
                           command("Transition: Cut", [this] { set_mode(CrossfadeMode::cut); }),
                           command("Transition: Linear", [this] { set_mode(CrossfadeMode::linear); }),
                           command("Transition: Smooth", [this] { set_mode(CrossfadeMode::smooth); }),
                       });
    menus.emplace_back("Tools", std::vector<ui::MenuItem>{command("Connections...", [this] { show_connections(); })});
    menus.emplace_back("Help", std::vector<ui::MenuItem>{
                                   command("About DeckCast Air", [this] { ui::show_about(root_.context(), about_); })});
    frame.emplace<ui::MenuBar>(std::move(menus));
}

/// Makes the header row.
void MainWindow::build_header(ui::Stack& frame) {
    auto& header = frame.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    header.set_padding(ui::Insets{16, 10, 16, 6}).set_align(ui::Align::center);
    header.emplace<ui::WordMark>("DeckCast Air", 24.0f);
    header.emplace<ui::Spacer>(0.0f).set_fixed_size({12, 0});
    for (usize i = 0; i < kViewCount; ++i) {
        const View v = kViews[i];
        auto& tab = header.emplace<ui::ToggleButton>(std::string(view_name(v)));
        tab.set_tooltip("Ctrl+" + std::to_string(i + 1));
        tab.on_change([this, v](bool) { show_view(v); });
        tabs_[i] = &tab;
    }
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
    on_air_label_ = &header.emplace<ui::Label>("OFF AIR", ui::TextRole::heading, ui::TextAlign::center);
    on_air_label_->set_fixed_size({80, 0});
}

/// Makes the panel of one deck.
void MainWindow::build_deck(ui::Grid& row, DeckId deck) {
    auto& panel = row.emplace<ui::Panel>(deck_name(deck));
    auto& body = panel.set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 6.0f));
    body.set_padding(ui::Insets::all(10)).set_align(ui::Align::stretch);
    DeckWidgets& w = decks_[index_of(deck)];
    w.state = &body.emplace<ui::Label>("Empty", ui::TextRole::caption);
    w.title = &body.emplace<ui::Label>("No item", ui::TextRole::heading);
    w.artist = &body.emplace<ui::Label>("", ui::TextRole::caption);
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

/// Makes the decks and the carts on the left, and the queue and the library on the right.
void MainWindow::build_requests_decks(ui::Stack& page) {
    auto& columns = page.emplace<ui::Stack>(ui::Axis::horizontal, 12.0f);
    columns.set_align(ui::Align::stretch);
    columns.set_flex(1);

    auto& left = columns.emplace<ui::Stack>(ui::Axis::vertical, 12.0f);
    left.set_align(ui::Align::stretch);
    left.set_flex(1.2f);
    auto& deck_row = left.emplace<ui::Grid>(2, 12.0f);
    build_deck(deck_row, DeckId::a);
    build_deck(deck_row, DeckId::b);

    auto& transition = left.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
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

    auto& aux = left.emplace<ui::Panel>("Aux deck (carts)");
    auto& aux_body = aux.set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 8.0f));
    aux_body.set_padding(ui::Insets::all(10)).set_align(ui::Align::stretch);
    auto& aux_row = aux_body.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    aux_row.set_align(ui::Align::center);
    aux_label_ = &aux_row.emplace<ui::Label>("No cart", ui::TextRole::body);
    aux_label_->set_flex(1);
    auto& aux_stop = aux_row.emplace<ui::Button>("Stop cart");
    aux_stop.on_click([this] { studio_.stop(DeckId::aux); });
    aux_bar_ = &aux_body.emplace<ui::ProgressBar>(0.0f);
    cart_grid_ = &aux_body.emplace<ui::Grid>(4, 8.0f);

    auto& right = columns.emplace<ui::Stack>(ui::Axis::vertical, 12.0f);
    right.set_align(ui::Align::stretch);
    right.set_flex(1);

    auto& queue = right.emplace<ui::Panel>("Queue and requests");
    queue.set_flex(1);
    auto& qbody = queue.set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 6.0f));
    qbody.set_padding(ui::Insets::all(8)).set_align(ui::Align::stretch);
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

    auto& library = right.emplace<ui::Panel>("Library");
    library.set_flex(1);
    auto& lbody = library.set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 6.0f));
    lbody.set_padding(ui::Insets::all(8)).set_align(ui::Align::stretch);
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
    lbuttons.emplace<ui::Button>("Add files...").on_click([this] {
        ui::FileDialogOptions o;
        o.title = "Add to the library";
        o.multiple = true;
        ui::show_file_dialog(root_.context(), o, [this](ui::FileDialogResult r) {
            if (r.status == ui::FileDialogStatus::chosen) {
                add_to_library(r.paths);
            }
        });
    });
}

/// Makes the Auto DJ view: the switch, the transition, the category weights and the separation rules.
void MainWindow::build_auto_dj(ui::Stack& page) {
    page.emplace<ui::Label>("Auto DJ", ui::TextRole::heading);
    auto& row = page.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
    row.set_align(ui::Align::center);
    auto_view_button_ = &row.emplace<ui::ToggleButton>("Auto DJ");
    auto_view_button_->on_change([this](bool on) { studio_.set_auto(on); });
    auto& next = row.emplace<ui::Button>("Start next", ui::ButtonKind::primary);
    next.on_click([this] { report(studio_.start_next()); });
    auto_summary_ = &page.emplace<ui::Label>("", ui::TextRole::body);
    auto_summary_->set_wrap(true);
    build_transition_editor(page);
    auto& note = page.emplace<ui::Label>(
        "Auto DJ plays the queue first. When the queue is empty, it picks a song from the library: a weighted "
        "random category that has a song that obeys the separation rules, then the song in it that played least "
        "recently. Edit the weights and the rules in the settings file for now. The clockwheel editor and the "
        "schedule come in milestone 5.",
        ui::TextRole::caption);
    note.set_wrap(true);
    page.emplace<ui::Spacer>();
}

/// Makes the transition editor: the mode, the length, the outro markers and the curve, and the gap killer.
void MainWindow::build_transition_editor(ui::Stack& page) {
    auto& row = page.emplace<ui::Stack>(ui::Axis::horizontal, 12.0f);
    row.set_align(ui::Align::stretch);

    auto& transition = row.emplace<ui::Panel>("Transition");
    transition.set_flex(1);
    auto& tbody = transition.set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 8.0f));
    tbody.set_padding(ui::Insets::all(10)).set_align(ui::Align::stretch);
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

    auto& gaps = row.emplace<ui::Panel>("Gap killer");
    gaps.set_flex(1);
    auto& gbody = gaps.set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 8.0f));
    gbody.set_padding(ui::Insets::all(10)).set_align(ui::Align::stretch);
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
    update_transition_editor();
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

/// Makes a page with the name of the view and its plan.
void MainWindow::build_plan(ui::Stack& page, View view, const char* plan) {
    page.emplace<ui::Label>(std::string(view_name(view)), ui::TextRole::heading);
    auto& text = page.emplace<ui::Label>(plan, ui::TextRole::body);
    text.set_wrap(true);
    page.emplace<ui::Label>("This view is not ready. See docs/roadmap.md for the plan.", ui::TextRole::caption);
    page.emplace<ui::Spacer>();
}

/// Shows the page of the view, and lights its tab.
void MainWindow::show_view(View view) {
    view_ = view;
    for (usize i = 0; i < kViewCount; ++i) {
        pages_[i]->set_visible(kViews[i] == view);
        tabs_[i]->set_on(kViews[i] == view);
    }
    relayout();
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
    const SeparationRules& rules = studio_.rotation().rules();
    const s64 window = std::max({rules.artist_ms, rules.title_ms, rules.album_ms, rules.track_ms});
    const s64 now = now_ms();
    if (auto plays = catalog_->plays_since(now - window); plays.ok()) {
        for (const auto& p : plays.value()) {
            Track t;
            t.id = p.track_id;
            t.title = p.title;
            t.artist = p.artist;
            t.album = p.album;
            studio_.rotation().record(t, p.played_at_ms);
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
    auto dialog = std::make_unique<ui::Dialog>("Song information", 520.0f);
    auto& body = dialog->set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 8.0f));
    body.set_padding(ui::Insets::all(12)).set_align(ui::Align::stretch);
    const auto field = [&body](const char* name, std::string value, const char* hint) {
        auto& row = body.emplace<ui::Stack>(ui::Axis::horizontal, 8.0f);
        row.set_align(ui::Align::center);
        row.emplace<ui::Label>(name, ui::TextRole::caption).set_fixed_size({96, 0});
        auto& f = row.emplace<ui::TextField>(std::move(value), hint);
        f.set_flex(1);
        return &f;
    };
    fields->title = field("Title", track.title, "Title");
    fields->artist = field("Artist", track.artist, "Artist");
    fields->album = field("Album", track.album, "Album");
    fields->category = field("Category", track.category, "For example Power or Recurrent");
    body.emplace<ui::Label>("Markers, in seconds from the start of the file", ui::TextRole::heading);
    fields->cue_in = field("Cue in", marker_text(track.cue_in_ms), "Start of the file");
    fields->intro = field("Intro ends", marker_text(track.intro_ms), "No intro");
    fields->outro = field("Outro", marker_text(track.outro_ms), "Not set");
    fields->cue_out = field("Cue out", marker_text(track.cue_out_ms), "End of the file");
    body.emplace<ui::Label>(
            "Length of the file: " +
                (track.duration_ms > 0 ? format_duration(track.duration_ms) : std::string("not known")) +
                (catalog_ != nullptr && track.id != 0 ? ". Save writes the shared music library."
                                                      : ". This item is not in the shared music library."),
            ui::TextRole::caption)
        .set_wrap(true);
    dialog->add_button("Cancel", {}, ui::DialogButton::cancel);
    dialog->add_button(
        "Save",
        [this, index, track, fields] {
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
                set_status("A marker is not a time. Type seconds, for example 12.5 or 1:02.25.");
                return;
            }
            edited.cue_in_ms = *cue_in;
            edited.intro_ms = *intro;
            edited.outro_ms = *outro;
            edited.cue_out_ms = *cue_out;
            if (auto r = save_song_info(index, edited); !r.ok()) {
                set_status(r.error().message);
                return;
            }
            set_status("Saved the song information of " + edited.title + ".");
        },
        ui::DialogButton::accept);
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

/// Runs the automation and updates all values that change with time.
void MainWindow::tick() {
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
    const s64 day = local_ms_of_day(clock_());
    clock_label_->set_text(format_clock(day));
    hour_label_->set_text("Top of hour " + format_duration(ms_to_top_of_hour(day)));
    if (segment_.running()) {
        const s64 left = segment_.remaining_ms(now);
        segment_label_->set_text((left < 0 ? "Over " : "Segment ") + format_duration(left < 0 ? -left : left));
    } else {
        segment_label_->set_text("No segment");
    }
    auto_button_->set_on(studio_.auto_dj());
    auto_view_button_->set_on(studio_.auto_dj());
    on_air_label_->set_text(studio_.on_air() && studio_.view(*studio_.on_air()).on_air ? "ON AIR" : "OFF AIR");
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

/// Shows text fields for the media server and the station server. Save applies them at once.
void MainWindow::show_connections() {
    struct Fields {
        ui::CheckBox* keep_on;
        ui::TextField* keep_url;
        ui::TextField* keep_token;
        ui::TextField* keep_host;
        ui::CheckBox* backline_on;
        ui::TextField* backline_url;
        ui::TextField* backline_token;
        ui::TextField* backline_channel;
    };
    auto dialog = std::make_unique<ui::Dialog>("Connections", 520.0f);
    auto& body = dialog->set_body(std::make_unique<ui::Stack>(ui::Axis::vertical, 8.0f));
    body.set_padding(ui::Insets::all(12)).set_align(ui::Align::stretch);
    auto fields = std::make_shared<Fields>();
    body.emplace<ui::Label>("Media server (DeckCast Keep)", ui::TextRole::heading);
    auto& keep_note = body.emplace<ui::Label>(
        "Air asks Keep for the path of each file on this computer. When this computer cannot read the storage, "
        "Air downloads the file into a cache and plays the copy.",
        ui::TextRole::caption);
    keep_note.set_wrap(true);
    fields->keep_on = &body.emplace<ui::CheckBox>("Use the media server", settings_.keep.enabled);
    fields->keep_url = &body.emplace<ui::TextField>(settings_.keep.url, "https://keep.example.lan:8443");
    fields->keep_token = &body.emplace<ui::TextField>(settings_.keep.token, "Token (keep_...)");
    fields->keep_host = &body.emplace<ui::TextField>(
        settings_.keep.host == 0 ? std::string() : std::to_string(settings_.keep.host), "Host ID of this computer");
    body.emplace<ui::Label>("Station server (DeckCast Backline)", ui::TextRole::heading);
    auto& backline_note = body.emplace<ui::Label>(
        "Air checks the link now. The rundown from the server and the commands come when the Backline API is "
        "ready. Air never waits for the server to stay on air.",
        ui::TextRole::caption);
    backline_note.set_wrap(true);
    fields->backline_on = &body.emplace<ui::CheckBox>("Use the station server", settings_.backline.enabled);
    fields->backline_url = &body.emplace<ui::TextField>(settings_.backline.url, "https://backline.example.lan");
    fields->backline_token = &body.emplace<ui::TextField>(settings_.backline.token, "Studio token");
    fields->backline_channel = &body.emplace<ui::TextField>(settings_.backline.channel, "Channel, for example fm");
    dialog->add_button("Cancel", {}, ui::DialogButton::cancel);
    dialog->add_button(
        "Save",
        [this, fields] {
            settings_.keep.enabled = fields->keep_on->checked();
            settings_.keep.url = fields->keep_url->text();
            settings_.keep.token = fields->keep_token->text();
            settings_.keep.host = std::strtoull(fields->keep_host->text().c_str(), nullptr, 10);
            settings_.backline.enabled = fields->backline_on->checked();
            settings_.backline.url = fields->backline_url->text();
            settings_.backline.token = fields->backline_token->text();
            settings_.backline.channel = fields->backline_channel->text();
            save();
            apply_connections();
        },
        ui::DialogButton::accept);
    ui::Dialog::show(root_.context(), std::move(dialog));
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
        KeepResolver keep(settings.keep, client);
        const KeepStatus k = keep.status();
        BacklineLink link(settings.backline, client);
        link.check();
        std::string keep_text = settings.keep.enabled ? (k.online ? k.message : "Offline") : "Off";
        std::string backline_text = std::string(to_string(link.state()));
        post_([this, alive = alive_, keep_text, backline_text] {
            if (alive->load()) {
                set_link_states(keep_text, backline_text);
            }
        });
        lock.lock();
    }
}

/// Uses the shortcuts of the menus. The keys are the same on all systems: the backend maps Command on macOS
/// to Control.
bool MainWindow::handle_key(const ui::KeyEvent& event) {
    if (event.type != ui::KeyType::down || (event.modifiers & ui::mod_control) == 0) {
        return false;
    }
    switch (event.character) {
        case '1': show_view(View::auto_dj); return true;
        case '2': show_view(View::requests_decks); return true;
        case '3': show_view(View::live_talk); return true;
        case '4': show_view(View::vinyl); return true;
        case 'n': report(studio_.start_next()); return true;
        case 'i':
            if (const auto rows = library_table_->selected_rows(); !rows.empty()) {
                show_song_info(rows.front());
            }
            return true;
        case 'd': studio_.set_auto(!studio_.auto_dj()); return true;
        case 'q':
            if (quit_) {
                quit_();
            }
            return true;
        default: return false;
    }
}

/// Asks the root for a new layout and a repaint.
void MainWindow::relayout() {
    root_.context().invalidate_layout();
    root_.context().invalidate();
}

}  // namespace dc::air::app
