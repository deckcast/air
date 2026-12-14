// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/media_resolver.hpp>
#include <deckcast/base/path.hpp>
#include <deckcast/net/http.hpp>

#include <nlohmann/json.hpp>

#include <system_error>
#include <utility>

namespace dc::air {

namespace {

/// Gives the bearer header of a token.
net::Fields auth_headers(const std::string& token) {
    return {{"Authorization", "Bearer " + token}};
}

/// Makes an error from a response with a status of 400 or more. Keep sends {"code", "message"}.
Error response_error(const net::HttpResponse& response) {
    std::string message = "The media server answered with status " + std::to_string(response.status) + ".";
    const auto body = nlohmann::json::parse(response.body, nullptr, false);
    if (body.is_object() && body.contains("message") && body["message"].is_string()) {
        message = "The media server: " + body["message"].get<std::string>();
    }
    return Error{response.status == 404 ? ErrorCode::not_found : ErrorCode::io, std::move(message)};
}

}  // namespace

/// Checks that the file exists.
Result<std::filesystem::path> LocalResolver::resolve(const Track& track) {
    std::error_code ec;
    if (track.file.empty() || !std::filesystem::is_regular_file(track.file, ec)) {
        return Error{ErrorCode::not_found, "The file " + path_to_utf8(track.file) + " does not exist."};
    }
    return track.file;
}

/// Keeps the settings and the client.
KeepResolver::KeepResolver(KeepSettings settings, std::shared_ptr<net::HttpClient> client)
    : settings_(std::move(settings)), client_(std::move(client)) {}

/// Removes a "/" at the end of the address, and adds the version prefix.
std::string KeepResolver::api_url(const std::string& path) const {
    std::string base = settings_.url;
    while (!base.empty() && base.back() == '/') {
        base.pop_back();
    }
    return base + "/api/v1" + path;
}

/// Names the copy "<id>" with the extension of the track file, so that FFmpeg sees the format.
std::filesystem::path KeepResolver::cache_file(u64 file_id, const std::filesystem::path& name) const {
    return settings_.cache_folder / (std::to_string(file_id) + path_to_utf8(name.extension()));
}

/// Order: the local file, the path that Keep gives for this host, a cached copy, a new download.
Result<std::filesystem::path> KeepResolver::resolve(const Track& track) {
    std::error_code ec;
    if (!track.file.empty() && std::filesystem::is_regular_file(track.file, ec)) {
        return track.file;
    }
    if (!track.keep_file) {
        return Error{ErrorCode::not_found, "The file " + path_to_utf8(track.file) + " does not exist."};
    }
    if (!settings_.enabled || client_ == nullptr) {
        return Error{ErrorCode::unsupported, "The track is on the media server, and the media server is off."};
    }
    const u64 id = *track.keep_file;
    if (settings_.host != 0) {
        auto path = ask_path(id);
        if (!path.ok()) {
            return path.error();
        }
        if (!path.value().empty() && std::filesystem::is_regular_file(path.value(), ec)) {
            return path;
        }
    }
    const auto cached = cache_file(id, track.file);
    if (std::filesystem::is_regular_file(cached, ec)) {
        return cached;
    }
    return download(id, track.file);
}

/// Sends POST /resolve with one file. A null path means that this host cannot read a replica.
Result<std::filesystem::path> KeepResolver::ask_path(u64 file_id) {
    net::HttpRequest request;
    request.method = "POST";
    request.url = api_url("/resolve");
    request.headers = auth_headers(settings_.token);
    request.headers.emplace_back("Content-Type", "application/json");
    request.body = nlohmann::json{{"host", settings_.host}, {"files", {file_id}}}.dump();
    auto response = client_->send(request);
    if (!response.ok()) {
        return response.error();
    }
    if (response.value().status >= 400) {
        return response_error(response.value());
    }
    const auto body = nlohmann::json::parse(response.value().body, nullptr, false);
    if (!body.is_object() || !body.contains("items") || !body["items"].is_array()) {
        return Error{ErrorCode::parse, "The media server sent a resolve answer that is not correct."};
    }
    for (const auto& item : body["items"]) {
        if (item.value("file", u64{0}) == file_id && item.contains("path") && item["path"].is_string()) {
            return path_from_utf8(item["path"].get<std::string>());
        }
    }
    return std::filesystem::path{};
}

/// Downloads to the cache folder. The HTTP client writes a ".part" file first.
Result<std::filesystem::path> KeepResolver::download(u64 file_id, const std::filesystem::path& name) {
    std::error_code ec;
    std::filesystem::create_directories(settings_.cache_folder, ec);
    if (ec) {
        return Error{ErrorCode::io, "Cannot make the cache folder " + path_to_utf8(settings_.cache_folder) + "."};
    }
    net::HttpRequest request;
    request.url = api_url("/files/" + std::to_string(file_id) + "/content");
    request.headers = auth_headers(settings_.token);
    request.timeout = std::chrono::milliseconds(30000);
    const auto target = cache_file(file_id, name);
    auto result = client_->download(request, target);
    if (!result.ok()) {
        return result.error();
    }
    return target;
}

/// Sends GET /status, which needs no token.
KeepStatus KeepResolver::status() {
    if (!settings_.enabled || client_ == nullptr || settings_.url.empty()) {
        return KeepStatus{false, "Off"};
    }
    net::HttpRequest request;
    request.url = api_url("/status");
    request.timeout = std::chrono::milliseconds(5000);
    auto response = client_->send(request);
    if (!response.ok()) {
        return KeepStatus{false, response.error().message};
    }
    if (response.value().status >= 400) {
        return KeepStatus{false, response_error(response.value()).message};
    }
    const auto body = nlohmann::json::parse(response.value().body, nullptr, false);
    std::string version = body.is_object() ? body.value("version", std::string{}) : std::string{};
    return KeepStatus{true, version.empty() ? std::string("Online") : "Keep " + version};
}

}  // namespace dc::air
