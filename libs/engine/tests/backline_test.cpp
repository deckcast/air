// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/backline.hpp>

#include <gtest/gtest.h>

#include "fake_http.hpp"

namespace dc::air {
namespace {

using client::LinkState;

/// Gives settings for a test server.
BacklineSettings server() {
    return BacklineSettings{{true, "https://backline.test", "studio-token"}, "fm"};
}

/// Checks Backline: off without settings.
TEST(Backline, OffWithoutSettings) {
    auto http = std::make_shared<test::FakeHttp>();
    BacklineLink link(BacklineSettings{}, http);
    EXPECT_EQ(link.check(), LinkState::off);
    EXPECT_TRUE(http->requests.empty());
}

/// Checks Backline: online and offline.
TEST(Backline, OnlineAndOffline) {
    auto http = std::make_shared<test::FakeHttp>();
    http->add(200, R"({"version":"0.1.0"})");
    http->add(503, "");
    BacklineLink link(server(), http);
    EXPECT_EQ(link.check(), LinkState::online);
    EXPECT_EQ(link.message(), "Backline 0.1.0");
    EXPECT_EQ(http->requests[0].url, "https://backline.test/api/v1/status");
    EXPECT_EQ(http->requests[0].headers[0].second, "Bearer studio-token");
    EXPECT_EQ(link.check(), LinkState::offline);
    EXPECT_EQ(link.check(), LinkState::offline);  // No connection.
    EXPECT_EQ(to_string(link.state()), "Offline");
}

}  // namespace
}  // namespace dc::air
