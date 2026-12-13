// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "main_window.hpp"

#include <deckcast/ui/surface.hpp>

#include <gtest/gtest.h>

#include <deque>
#include <vector>

namespace dc::air::app {
namespace {

struct WindowTest : ::testing::Test {
    ui::Root root{ui::Theme::make(ui::Product::air, ui::Mode::dark)};
    SwitchResolver resolver{std::make_shared<LocalResolver>()};
    Studio studio{StudioConfig{}, resolver, demo_opener()};
    std::deque<std::function<void()>> posted;
    MainWindow window{root,       studio, resolver,
                      Settings{}, {},     [this](std::function<void()> fn) { posted.push_back(std::move(fn)); },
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
        return window.handle_key(e);
    }
};

/// Checks WindowTest: starts on requests and decks.
TEST_F(WindowTest, StartsOnRequestsAndDecks) {
    EXPECT_EQ(window.view(), View::requests_decks);
    paint();
}

/// Checks WindowTest: shortcuts switch views.
TEST_F(WindowTest, ShortcutsSwitchViews) {
    EXPECT_TRUE(ctrl('1'));
    EXPECT_EQ(window.view(), View::auto_dj);
    EXPECT_TRUE(ctrl('4'));
    EXPECT_EQ(window.view(), View::vinyl);
    EXPECT_TRUE(ctrl('3'));
    EXPECT_EQ(window.view(), View::live_talk);
    paint();
    EXPECT_FALSE(ctrl('x'));
    ui::KeyEvent plain;
    plain.character = '1';
    EXPECT_FALSE(window.handle_key(plain));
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

}  // namespace
}  // namespace dc::air::app
