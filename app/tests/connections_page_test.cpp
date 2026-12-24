// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "connections_page.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace dc::air::app {
namespace {

/// Collects the text fields below a widget, in their order.
void collect_fields(const ui::Widget& from, std::vector<ui::TextField*>& out) {
    for (const auto& child : from.children()) {
        if (auto* field = dynamic_cast<ui::TextField*>(child.get())) {
            out.push_back(field);
        }
        collect_fields(*child, out);
    }
}

/// Checks that the page keeps the settings when nothing changed, and that it refuses a wrong input.
TEST(ConnectionsPage, ChecksAndSaves) {
    KeepSettings keep;
    keep.enabled = true;
    keep.url = "https://keep.test";
    keep.host = 7;
    BacklineSettings backline;
    backline.channel = "fm";
    int saves = 0;
    ConnectionsPage page(keep, backline, [&] { ++saves; });
    dc::app::Form form;
    page.build(form);
    std::vector<ui::TextField*> fields;
    collect_fields(form, fields);
    ASSERT_EQ(fields.size(), 6U);  // Address, token and host ID of Keep, then address, token and channel of Backline.
    EXPECT_EQ(page.check(), "");
    page.save();
    EXPECT_EQ(saves, 1);
    EXPECT_TRUE(keep.enabled);
    EXPECT_EQ(keep.host, 7U);
    EXPECT_EQ(backline.channel, "fm");

    fields[2]->set_text("12x");
    EXPECT_EQ(page.check(), "The host ID is not a number.");
    fields[2]->set_text("");
    EXPECT_EQ(page.check(), "");
    fields[0]->set_text("");
    EXPECT_NE(page.check(), "");
    fields[0]->set_text("https://new.test");
    page.save();
    EXPECT_EQ(keep.url, "https://new.test");
    EXPECT_EQ(keep.host, 0U);
}

}  // namespace
}  // namespace dc::air::app
