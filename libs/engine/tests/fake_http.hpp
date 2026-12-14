// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// An HTTP client for the tests. It keeps the requests and gives prepared responses.

#include <deckcast/net/http.hpp>

#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace dc::air::test {

/// Gives the responses in order. With no responses left, send() fails with io.
class FakeHttp final : public net::HttpClient {
public:
    /// Adds a response.
    void add(int status, std::string body) { responses_.push_back(net::HttpResponse{status, {}, std::move(body), {}}); }

    /// Keeps the request and gives the next response.
    Result<net::HttpResponse> send(const net::HttpRequest& request) override {
        requests.push_back(request);
        if (responses_.empty()) {
            return Error{ErrorCode::io, "No connection."};
        }
        auto r = std::move(responses_.front());
        responses_.pop_front();
        return r;
    }

    std::vector<net::HttpRequest> requests;  ///< The requests, in order.

private:
    std::deque<net::HttpResponse> responses_;
};

}  // namespace dc::air::test
