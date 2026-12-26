// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "main_window.hpp"

#include <deckcast/ui/surface.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <deque>
#include <vector>

namespace dc::air::app {
namespace {

struct WindowTest : ::testing::Test {
    ui::Root root{ui::Theme::make(ui::Product::air, ui::Mode::dark)};
    SwitchResolver resolver{std::make_shared<LocalResolver>()};
    Studio studio{StudioConfig{}, resolver, demo_opener()};
    LiveDesk desk{{.backend = audio::Backend::null}, studio.output()};
    std::deque<std::function<void()>> posted;
    MainWindow window{root,
                      studio,
                      desk,
                      resolver,
                      Settings{},
                      {},
                      [this](std::function<void()> fn) { posted.push_back(std::move(fn)); },
                      {}};

    /// Lays out and paints the window, so that the test also covers the paint code.
    void paint() {
        const ui::Size size{1280, 800};
        root.layout(size);
        ui::SoftwareSurface surface(size, 1.0f);
        root.paint(surface.begin());
        surface.end();
    }

    /// Sends Ctrl and a character to the window.
    bool ctrl(char c) {
        ui::KeyEvent e;
        e.modifiers = ui::mod_control;
        e.character = c;
        return window.commands().handle_key(root, e);
    }

    /// Sends the Delete key to the window.
    bool del() {
        ui::KeyEvent e;
        e.key = ui::Key::del;
        return window.commands().handle_key(root, e);
    }

    /// Finds the table that shows a model, or gives nullptr.
    static ui::Table* find_table(ui::Widget& from, const ui::TableModel& model) {
        if (auto* table = dynamic_cast<ui::Table*>(&from); table != nullptr && &table->model() == &model) {
            return table;
        }
        for (const auto& child : from.children()) {
            if (ui::Table* found = find_table(*child, model)) {
                return found;
            }
        }
        return nullptr;
    }
};

/// Checks WindowTest: starts on requests and decks.
TEST_F(WindowTest, StartsOnRequestsAndDecks) {
    EXPECT_EQ(window.view_id(), "requests_decks");
    paint();
}

/// Checks WindowTest: all commands are valid, and each command is in a menu.
TEST_F(WindowTest, CommandsAreInTheMenus) {
    const auto problems = window.problems();
    EXPECT_TRUE(problems.empty()) << problems.front();
}

/// Checks WindowTest: the menu shows a check mark at the present transition.
TEST_F(WindowTest, MenuShowsTheTransition) {
    EXPECT_TRUE(window.commands().run("transition.cut"));
    EXPECT_TRUE(window.commands().checked("transition.cut"));
    EXPECT_FALSE(window.commands().checked("transition.smooth"));
}

/// Checks WindowTest: shortcuts switch views.
TEST_F(WindowTest, ShortcutsSwitchViews) {
    EXPECT_TRUE(ctrl('1'));
    EXPECT_EQ(window.view_id(), "auto_dj");
    EXPECT_TRUE(ctrl('4'));
    EXPECT_EQ(window.view_id(), "vinyl");
    EXPECT_TRUE(ctrl('3'));
    EXPECT_EQ(window.view_id(), "live_talk");
    paint();
    EXPECT_FALSE(ctrl('x'));
    ui::KeyEvent plain;
    plain.character = '1';
    EXPECT_FALSE(window.commands().handle_key(root, plain));
}

/// Checks WindowTest: Ctrl+O opens the file dialog, and no shortcut acts behind the dialog.
TEST_F(WindowTest, AddFilesShortcut) {
    paint();
    EXPECT_TRUE(ctrl('o'));
    EXPECT_EQ(root.popup_count(), 1U);
    EXPECT_FALSE(ctrl('o'));
    EXPECT_FALSE(ctrl('1'));
    EXPECT_EQ(root.popup_count(), 1U);
    EXPECT_EQ(window.view_id(), "requests_decks");
}

/// Checks WindowTest: Delete removes the selected items, and only when the queue table has the focus.
TEST_F(WindowTest, DeleteShortcutRemovesFromTheQueue) {
    window.set_media(demo_library(), demo_carts());
    for (usize i = 0; i < 3; ++i) {
        window.queue_library_item(i);
    }
    paint();
    ui::Table* queue = find_table(*root.content(), window.queue_rows());
    ui::Table* library = find_table(*root.content(), window.library_rows());
    ASSERT_NE(queue, nullptr);
    ASSERT_NE(library, nullptr);
    queue->select(root.context(), 1);

    root.set_focus(library);
    EXPECT_FALSE(del());
    EXPECT_EQ(window.queue_rows().row_count(), 3U);

    root.set_focus(queue);
    EXPECT_TRUE(del());
    ASSERT_EQ(window.queue_rows().row_count(), 2U);
    EXPECT_EQ(window.queue_rows().cell(0, 1), "Signal Fire");
    EXPECT_EQ(window.queue_rows().cell(1, 1), "Cream and Static");
}

/// Checks WindowTest: auto dj shortcut.
TEST_F(WindowTest, AutoDjShortcut) {
    EXPECT_FALSE(studio.auto_dj());
    EXPECT_TRUE(ctrl('d'));
    EXPECT_TRUE(studio.auto_dj());
}

/// Checks WindowTest: queue table follows the queue.
TEST_F(WindowTest, QueueTableFollowsTheQueue) {
    window.set_media(demo_library(), demo_carts());
    window.queue_library_item(0);
    window.queue_library_item(1);
    window.queue_library_item(99);  // Not in the library: no change.
    ASSERT_EQ(window.queue_rows().row_count(), 2U);
    EXPECT_EQ(window.queue_rows().cell(0, 1), "Signal Fire");
    EXPECT_EQ(window.queue_rows().cell(1, 0), "0:28");  // Starts after the first item, less the 4 s overlap.
    paint();
}

/// Checks WindowTest: start next plays the queue.
TEST_F(WindowTest, StartNextPlaysTheQueue) {
    window.set_media(demo_library(), demo_carts());
    window.queue_library_item(2);
    EXPECT_TRUE(ctrl('n'));
    for (int i = 0; i < 200 && !studio.on_air(); ++i) {
        studio.wait_for_loader();
        window.tick();
    }
    ASSERT_TRUE(studio.on_air().has_value());
    EXPECT_EQ(window.status_text(), "On air: Mira Vale - Cream and Static");
    paint();
}

/// Checks WindowTest: empty queue shows message.
TEST_F(WindowTest, EmptyQueueShowsMessage) {
    EXPECT_TRUE(ctrl('n'));
    EXPECT_EQ(window.status_text(), "The queue is empty.");
}

/// Checks WindowTest: link states in status bar.
TEST_F(WindowTest, LinkStatesInStatusBar) {
    window.set_link_states("Keep 0.1.0", "Offline");
    paint();
}

/// Makes a memory catalog with two demo tones.
std::unique_ptr<Catalog> demo_catalog() {
    auto catalog = std::move(Catalog::open_memory()).value();
    for (int i = 0; i < 2; ++i) {
        library::Track t;
        t.path = i == 0 ? "demo:30000:440" : "demo:20000:660";
        t.title = i == 0 ? "First" : "Second";
        t.artist = "Tone";
        t.grouping = "Power";
        t.length_ms = i == 0 ? 30000 : 20000;
        EXPECT_TRUE(catalog->library().add_track(t).ok());
    }
    return catalog;
}

/// Checks WindowTest: the catalog fills the library, save writes it, and a play goes into its history.
TEST_F(WindowTest, CatalogFillsLibraryAndLogsPlays) {
    auto catalog = demo_catalog();
    window.set_catalog(catalog.get());
    ASSERT_EQ(window.library_rows().row_count(), 2U);
    EXPECT_EQ(window.library_rows().cell(0, 2), "Power");

    Track edited = studio.library()[0];
    edited.title = "First (edit)";
    edited.cue_in_ms = 500;
    edited.outro_ms = 26000;
    window.queue_library_item(0);
    ASSERT_TRUE(window.save_song_info(0, edited).ok());
    EXPECT_EQ(window.library_rows().cell(0, 0), "First (edit)");
    EXPECT_EQ(window.queue_rows().cell(0, 1), "First (edit)");
    const auto stored = catalog->find(edited.id);
    ASSERT_TRUE(stored.ok() && stored.value());
    EXPECT_EQ(stored.value()->title, "First (edit)");
    EXPECT_EQ(stored.value()->cue_in_ms, 500);
    EXPECT_EQ(stored.value()->outro_ms, 26000);

    // A cue out before the cue in is not saved.
    Track wrong = edited;
    wrong.cue_out_ms = 100;
    const auto refused = window.save_song_info(0, wrong);
    ASSERT_FALSE(refused.ok());
    EXPECT_EQ(refused.error().code, ErrorCode::invalid_argument);

    // The queue starts the edited item. Its play goes into the history of the shared library.
    EXPECT_TRUE(ctrl('n'));
    for (int i = 0; i < 200 && !studio.on_air(); ++i) {
        studio.wait_for_loader();
        window.tick();
    }
    ASSERT_TRUE(studio.on_air().has_value());
    window.tick();
    const auto plays = catalog->plays_since(0);
    ASSERT_TRUE(plays.ok());
    ASSERT_EQ(plays.value().size(), 1U);
    EXPECT_EQ(plays.value()[0].track_id, edited.id);
    EXPECT_EQ(plays.value()[0].title, "First (edit)");
    const auto stats = catalog->play_stats(edited.id);
    ASSERT_TRUE(stats.ok());
    EXPECT_EQ(stats.value().play_count, 1);
    // The statistics of the other programs do not change.
    const auto floor = catalog->library().play_stats(library::apps::floor, static_cast<library::TrackId>(edited.id));
    ASSERT_TRUE(floor.ok());
    EXPECT_EQ(floor.value().play_count, 0);

    // A new window (a restart) fills the rotation history from Air's play log.
    ui::Root other_root{ui::Theme::make(ui::Product::air, ui::Mode::dark)};
    Studio restarted{StudioConfig{}, resolver, demo_opener()};
    LiveDesk other_desk{{.backend = audio::Backend::null}, restarted.output()};
    MainWindow again{other_root, restarted, other_desk, resolver, Settings{}, {}, [](std::function<void()>) {}, {}};
    again.set_catalog(catalog.get());
    const s64 played_at = plays.value()[0].played_at_ms;
    EXPECT_FALSE(restarted.rotation().allowed(rotation_item(edited), played_at + 1));
    EXPECT_TRUE(
        restarted.rotation().allowed(rotation_item(edited), played_at + restarted.rotation().rules().longest_ms()));
    window.set_catalog(nullptr);
}

/// Checks WindowTest: the transition editor changes the studio and the settings.
TEST_F(WindowTest, TransitionEditor) {
    window.set_transition_length(6250);
    EXPECT_EQ(window.settings().crossfade.duration_ms, 6250);
    EXPECT_EQ(studio.crossfade().duration_ms, 6250);
    window.set_transition_length(60000);
    EXPECT_EQ(studio.crossfade().duration_ms, 15000);
    GapSettings gaps;
    gaps.threshold_db = -60.0f;
    window.set_gap_killer(gaps);
    EXPECT_FLOAT_EQ(studio.gap_killer().threshold_db, -60.0f);
    EXPECT_FLOAT_EQ(window.settings().gaps.threshold_db, -60.0f);
    window.show_view(View::auto_dj);
    paint();
}

/// Checks WindowTest: a panel can go into a different view and keeps its state, and show_view finds a moved view.
TEST_F(WindowTest, PanelsAndViewsCanChange) {
    window.set_media(demo_library(), demo_carts());
    window.queue_library_item(0);
    window.show_view(View::auto_dj);
    paint();
    ASSERT_NE(find_table(*root.content(), window.queue_rows()), nullptr);
    EXPECT_FALSE(find_table(*root.content(), window.queue_rows())->parent()->parent()->visible());
    EXPECT_TRUE(window.commands().run("panel.queue"));
    paint();
    EXPECT_TRUE(find_table(*root.content(), window.queue_rows())->parent()->parent()->visible());

    // The user moves Requests and decks to the first place.
    dc::Settings saved;
    saved.set("view_list", "requests_decks auto_dj");
    saved.set("program_views", "auto_dj requests_decks live_talk vinyl");
    window.load_layout(saved);
    window.show_view(View::requests_decks);
    EXPECT_EQ(window.view_id(), "requests_decks");
    window.show_view(View::vinyl);  // The user deleted it: no change.
    EXPECT_EQ(window.view_id(), "requests_decks");
    EXPECT_TRUE(ctrl('1'));
    EXPECT_EQ(window.view_id(), "requests_decks");
}

/// Checks WindowTest: the song information editor opens on a library item and paints.
TEST_F(WindowTest, SongInformationDialog) {
    window.set_media(demo_library(), demo_carts());
    EXPECT_TRUE(ctrl('i'));  // No selection: no dialog.
    window.show_song_info(0);
    window.show_song_info(999);  // Not in the library: no dialog.
    paint();
    Track edited = studio.library()[0];
    edited.intro_ms = edited.duration_ms + 1000;
    EXPECT_FALSE(window.save_song_info(0, edited).ok());
    EXPECT_FALSE(window.save_song_info(999, studio.library()[0]).ok());
}

/// Checks that the last part of the header, ON AIR, is in the window at each size, and that all parts show again in a
/// wide window. The width 1100 is the smallest window, and 1152 is a
/// window of 1440 pixels at a size of 125 %.
TEST_F(WindowTest, OnAirAlwaysShows) {
    const auto visible_parts = [&](f32 width) {
        root.layout({width, 700});
        window.tick();
        root.layout({width, 700});
        const auto parts = window.header().children();
        EXPECT_LE(parts.back()->bounds().right(), width) << "at width " << width;
        return std::ranges::count_if(parts, [](const auto& p) { return p->visible(); });
    };
    const auto all = visible_parts(1440);
    EXPECT_LT(visible_parts(1152), all);
    EXPECT_LT(visible_parts(1100), all);
    (void)visible_parts(900);
    EXPECT_EQ(visible_parts(1440), all);
}

/// Finds a button by its text, or gives nullptr.
ui::Button* find_button(ui::Widget& from, std::string_view text) {
    for (const auto& child : from.children()) {
        if (auto* button = dynamic_cast<ui::Button*>(child.get()); button != nullptr && button->text() == text) {
            return button;
        }
        if (ui::Button* found = find_button(*child, text)) {
            return found;
        }
    }
    return nullptr;
}

/// Clicks a button with the keyboard.
void press(ui::Root& root, ui::Button* button) {
    ASSERT_NE(button, nullptr);
    root.set_focus(button);
    ui::KeyEvent e;
    e.key = ui::Key::enter;
    static_cast<void>(root.dispatch(e));
}

/// Checks WindowTest: without inputs, the microphone command tells the person what to do.
TEST_F(WindowTest, LiveTalkWithoutInputs) {
    window.show_view(View::live_talk);
    paint();
    EXPECT_NE(find_button(*root.content(), "Set up the inputs..."), nullptr);
    EXPECT_TRUE(ctrl('m'));
    EXPECT_NE(window.status_text().find("no host microphone"), std::string::npos);
    EXPECT_TRUE(ctrl('k'));
    EXPECT_FALSE(window.status_text().empty());
}

/// Checks WindowTest: the microphone, a guest and a caller go on air, and a dump works.
TEST_F(WindowTest, LiveTalkRunsAShow) {
    s64 now = 1'700'000'000'000;
    window.set_wall_clock([&now] { return std::chrono::system_clock::time_point(std::chrono::milliseconds(now)); });
    window.set_talk(demo_talk());
    EXPECT_EQ(window.settings().talk.inputs.size(), 5U);
    window.show_view(View::live_talk);
    window.tick();
    paint();
    ASSERT_TRUE(desk.connected(0)) << "The null device is the default device.";
    EXPECT_FALSE(window.commands().checked("live.mic"));
    EXPECT_TRUE(ctrl('m'));
    EXPECT_TRUE(window.commands().checked("live.mic"));
    window.tick();
    paint();

    // The first Ready button is that of Guest 1.
    press(root, find_button(*root.content(), "Ready"));
    window.tick();
    press(root, find_button(*root.content(), "Put on air"));
    EXPECT_TRUE(desk.on(1));

    ASSERT_TRUE(desk.set_ready(3, now).ok());
    EXPECT_FALSE(desk.set_on(3, true, now).ok()) << "A caller needs the delay.";
    press(root, find_button(*root.content(), "Build"));
    now += 200'000;
    window.tick();
    EXPECT_TRUE(desk.set_on(3, true, now).ok());
    EXPECT_TRUE(ctrl('k'));
    EXPECT_NE(window.status_text().find("7.0 s"), std::string::npos) << window.status_text();
}

/// Checks WindowTest: the settings window has the page of the Live talk view.
TEST_F(WindowTest, LiveTalkSettings) {
    paint();
    EXPECT_TRUE(window.commands().run("live.settings"));
    EXPECT_EQ(root.popup_count(), 1U);
    paint();
}

}  // namespace
}  // namespace dc::air::app
