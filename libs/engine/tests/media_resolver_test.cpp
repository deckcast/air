// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/media_resolver.hpp>

#include <gtest/gtest.h>

#include <fstream>

#include "fake_http.hpp"

namespace dc::air {
namespace {

/// Makes an empty test folder.
std::filesystem::path folder(const char* name) {
    auto dir = std::filesystem::temp_directory_path() / "air-tests" / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

/// Writes a small file.
void touch(const std::filesystem::path& file) {
    std::ofstream(file) << "audio";
}

/// Makes Keep settings for a test folder.
KeepSettings keep(const std::filesystem::path& dir) {
    KeepSettings s;
    s.enabled = true;
    s.url = "https://keep.test/";
    s.token = "keep_secret";
    s.host = 7;
    s.cache_folder = dir / "cache";
    return s;
}

/// Checks LocalResolver: needs an existing file.
TEST(LocalResolver, NeedsAnExistingFile) {
    const auto dir = folder("local");
    Track t;
    t.file = dir / "a.flac";
    LocalResolver r;
    EXPECT_EQ(r.resolve(t).error().code, ErrorCode::not_found);
    touch(t.file);
    EXPECT_EQ(r.resolve(t).value(), t.file);
}

/// Checks KeepResolver: local file needs no request.
TEST(KeepResolver, LocalFileNeedsNoRequest) {
    const auto dir = folder("keep-local");
    auto http = std::make_shared<test::FakeHttp>();
    KeepResolver r(keep(dir), http);
    Track t;
    t.file = dir / "a.flac";
    t.keep_file = 5;
    touch(t.file);
    EXPECT_EQ(r.resolve(t).value(), t.file);
    EXPECT_TRUE(http->requests.empty());
}

/// Checks KeepResolver: uses the path of this host.
TEST(KeepResolver, UsesThePathOfThisHost) {
    const auto dir = folder("keep-path");
    const auto mounted = dir / "mounted.flac";
    touch(mounted);
    auto http = std::make_shared<test::FakeHttp>();
    http->add(200, R"({"items":[{"file":101,"path":")" + mounted.generic_string() + R"(","replica":5,"storage":2}]})");
    KeepResolver r(keep(dir), http);
    Track t;
    t.file = "/nowhere/a.flac";
    t.keep_file = 101;
    auto path = r.resolve(t);
    ASSERT_TRUE(path.ok()) << path.error().message;
    EXPECT_EQ(path.value(), std::filesystem::path(mounted.generic_string()));
    ASSERT_EQ(http->requests.size(), 1U);
    EXPECT_EQ(http->requests[0].method, "POST");
    EXPECT_EQ(http->requests[0].url, "https://keep.test/api/v1/resolve");
    EXPECT_EQ(http->requests[0].body, R"({"files":[101],"host":7})");
    EXPECT_EQ(http->requests[0].headers,
              (net::Fields{{"Content-Type", "application/json"}, {"Authorization", "Bearer keep_secret"}}));
}

/// Checks KeepResolver: downloads when this host has no replica.
TEST(KeepResolver, DownloadsWhenThisHostHasNoReplica) {
    const auto dir = folder("keep-download");
    auto http = std::make_shared<test::FakeHttp>();
    http->add(200, R"({"items":[{"file":102,"path":null,"sources":[{"replica":9,"storage":4}]}]})");
    http->add(200, "RIFF....");
    KeepResolver r(keep(dir), http);
    Track t;
    t.file = "/nowhere/b.wav";
    t.keep_file = 102;
    auto path = r.resolve(t);
    ASSERT_TRUE(path.ok()) << path.error().message;
    EXPECT_EQ(path.value(), dir / "cache" / "102.wav");
    EXPECT_TRUE(std::filesystem::is_regular_file(path.value()));
    ASSERT_EQ(http->requests.size(), 2U);
    EXPECT_EQ(http->requests[1].url, "https://keep.test/api/v1/files/102/content");
    // The second time, the cache has the file. Only the resolve request goes out.
    http->add(200, R"({"items":[{"file":102,"path":null}]})");
    EXPECT_TRUE(r.resolve(t).ok());
    EXPECT_EQ(http->requests.size(), 3U);
}

/// Checks KeepResolver: errors from keep.
TEST(KeepResolver, ErrorsFromKeep) {
    const auto dir = folder("keep-error");
    auto http = std::make_shared<test::FakeHttp>();
    http->add(401, R"({"code":"unauthorized","message":"The token is revoked."})");
    KeepResolver r(keep(dir), http);
    Track t;
    t.keep_file = 1;
    auto path = r.resolve(t);
    ASSERT_FALSE(path.ok());
    EXPECT_EQ(path.error().message, "The media server: The token is revoked.");
}

/// Checks KeepResolver: off means no requests.
TEST(KeepResolver, OffMeansNoRequests) {
    const auto dir = folder("keep-off");
    auto settings = keep(dir);
    settings.enabled = false;
    auto http = std::make_shared<test::FakeHttp>();
    KeepResolver r(settings, http);
    Track t;
    t.keep_file = 1;
    EXPECT_EQ(r.resolve(t).error().code, ErrorCode::unsupported);
    EXPECT_TRUE(http->requests.empty());
}

/// The link shows the version of Keep, and changes to offline when Keep does not answer.
TEST(KeepLink, Status) {
    using client::LinkState;
    const auto settings = keep(folder("keep-status"));
    auto http = std::make_shared<test::FakeHttp>();
    http->add(200, R"({"version":"0.1.0"})");
    http->add(200, "not JSON");
    KeepLink link(settings, http);
    EXPECT_EQ(link.check(), LinkState::online);
    EXPECT_EQ(link.message(), "Keep 0.1.0");
    EXPECT_EQ(http->requests[0].url, "https://keep.test/api/v1/status");
    EXPECT_EQ(link.check(), LinkState::online);
    EXPECT_EQ(link.message(), "Online");
    EXPECT_EQ(link.check(), LinkState::offline);  // No more responses: no connection.
}

/// A link that is off sends nothing.
TEST(KeepLink, Off) {
    auto settings = keep(folder("keep-link-off"));
    settings.enabled = false;
    auto http = std::make_shared<test::FakeHttp>();
    KeepLink link(settings, http);
    EXPECT_EQ(link.check(), client::LinkState::off);
    EXPECT_FALSE(link.path_on_host(1, 7).ok());
    EXPECT_FALSE(link.download_file(1, settings.cache_folder / "1").ok());
    EXPECT_TRUE(http->requests.empty());
}

/// A wrong answer of Keep gives an error, and an item with wrong types is not used.
TEST(KeepLink, WrongAnswers) {
    auto http = std::make_shared<test::FakeHttp>();
    http->add(200, "[]");
    http->add(200, R"({"items":[1,{"file":"1","path":"/x"},{"file":1,"path":2}]})");
    KeepLink link(keep(folder("keep-wrong")), http);
    EXPECT_EQ(link.path_on_host(1, 7).error().code, ErrorCode::parse);
    EXPECT_EQ(link.path_on_host(1, 7).value(), std::filesystem::path());
}

}  // namespace
}  // namespace dc::air
