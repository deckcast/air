// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "talk_page.hpp"
#include "media.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace dc::air::app {
namespace {

/// Collects the widgets of a type below a widget, in their order.
template <class W>
void collect(const ui::Widget& from, std::vector<W*>& out) {
    for (const auto& child : from.children()) {
        if (auto* widget = dynamic_cast<W*>(child.get())) {
            out.push_back(widget);
        }
        collect(*child, out);
    }
}

struct TalkPageTest : ::testing::Test {
    TalkSettings saved;
    std::string refusal;
    dc::app::Form form;
    std::vector<ui::TextField*> texts;
    std::vector<ui::Dropdown*> lists;

    /// Makes a page with two capture devices.
    TalkPage make(const TalkSettings& settings) {
        TalkDevices devices;
        devices.inputs = {{"01", "Studio mic", true}, {"02", "USB phone box", false}};
        return TalkPage(
            settings, devices,
            [this](const TalkSettings& s) {
                const auto checked = dc::air::check(s);
                return checked.ok() ? refusal : checked.error().message;
            },
            [this](const TalkSettings& s) { saved = s; });
    }

    /// Builds the page and finds its fields.
    void build(TalkPage& page) {
        page.build(form);
        collect(form, texts);
        collect(form, lists);
        ASSERT_EQ(texts.size(), 4U + 2U * kTalkChannels);  // Four values, then a name and a channel for each input.
        ASSERT_EQ(lists.size(), 1U + 2U * kTalkChannels);  // The headphones, then a kind and a device for each input.
    }
};

/// Checks that the page keeps the settings when nothing changed, also a device that is not connected.
TEST_F(TalkPageTest, KeepsTheSettings) {
    TalkSettings settings = demo_talk();
    settings.inputs[0].device_id = "02";
    settings.inputs[0].device_name = "USB phone box";
    settings.inputs[1].device_id = "99";
    settings.inputs[1].first_channel = 2;
    TalkPage page = make(settings);
    build(page);
    EXPECT_EQ(page.check(), "");
    page.save();
    EXPECT_NEAR(saved.talk_over_gain, settings.talk_over_gain, 0.01F);
    saved.talk_over_gain = settings.talk_over_gain;
    // The demo inputs without an id use the default device, which has no name.
    for (usize i = 2; i < settings.inputs.size(); ++i) {
        settings.inputs[i].device_name.clear();
    }
    EXPECT_EQ(saved, settings);
}

/// Checks that a new input gets its device, and that Off removes an input.
TEST_F(TalkPageTest, AddsAndRemovesInputs) {
    TalkPage page = make({});
    build(page);
    lists[3]->set_selected(1);  // The kind of channel 2.
    EXPECT_NE(page.check(), "") << "The input has no name.";
    texts[6]->set_text("Host");
    lists[4]->set_selected(2);
    EXPECT_EQ(page.check(), "");
    page.save();
    ASSERT_EQ(saved.inputs.size(), 1U);
    EXPECT_EQ(saved.inputs[0].name, "Host");
    EXPECT_EQ(saved.inputs[0].device_id, "02");
    lists[3]->set_selected(0);
    page.save();
    EXPECT_TRUE(saved.inputs.empty());
}

/// Checks that wrong numbers and a refusal of the program stay in the window.
TEST_F(TalkPageTest, ShowsProblems) {
    TalkPage page = make({});
    build(page);
    texts[0]->set_text("ten");
    EXPECT_EQ(page.check(), "The length of the delay must be a whole number from 1 to 60.");
    texts[0]->set_text("5");
    EXPECT_NE(page.check(), "") << "The dump is longer than the delay.";
    texts[1]->set_text("5");
    EXPECT_EQ(page.check(), "");
    refusal = "Take all the channels off air before you change the inputs.";
    EXPECT_EQ(page.check(), refusal);
}

}  // namespace
}  // namespace dc::air::app
