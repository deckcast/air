// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/keep_link.hpp>
#include <deckcast/base/path.hpp>
#include <deckcast/net/http.hpp>

#include <nlohmann/json.hpp>

#include <chrono>
#include <string>
#include <utility>

namespace dc::air {

namespace {

/// Tells the presenter which server the error is from.
Error keep_error(const Error& error) {
    return Error{error.code, "The media server: " + error.message};
}

}  // namespace

/// The base class does the state check.
KeepLink::KeepLink(const KeepSettings& settings, std::shared_ptr<net::HttpClient> client)
    : StationLink(settings, std::move(client), "Keep") {}

/// Sends one file. A null path means that the host cannot read a replica.
Result<std::filesystem::path> KeepLink::path_on_host(u64 file_id, u64 host) {
    const std::string body = nlohmann::json{{"host", host}, {"files", {file_id}}}.dump();
    const auto response = send({"POST", "/resolve", body, {{"Content-Type", "application/json"}}});
    if (!response) {
        return keep_error(response.error());
    }
    const auto answer = nlohmann::json::parse(response.value().body, nullptr, false);
    if (!answer.is_object() || !answer.contains("items") || !answer["items"].is_array()) {
        return Error{ErrorCode::parse, "The media server sent a resolve answer that is not correct."};
    }
    for (const auto& item : answer["items"]) {
        if (item.is_object() && item.value("file", nlohmann::json()) == file_id && item.contains("path") &&
            item["path"].is_string()) {
            return path_from_utf8(item["path"].get<std::string>());
        }
    }
    return std::filesystem::path{};
}

/// The HTTP client writes a ".part" file first.
Result<void> KeepLink::download_file(u64 file_id, const std::filesystem::path& target) {
    client::ApiRequest request;
    request.path = "/files/" + std::to_string(file_id) + "/content";
    request.timeout = std::chrono::milliseconds(30000);
    if (const auto result = download(request, target); !result) {
        return keep_error(result.error());
    }
    return {};
}

}  // namespace dc::air
