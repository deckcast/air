// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <deckcast/air/backline.hpp>

#include <utility>

namespace dc::air {

/// The base class does the state check.
BacklineLink::BacklineLink(const BacklineSettings& settings, std::shared_ptr<net::HttpClient> client)
    : StationLink(settings, std::move(client), "Backline") {}

}  // namespace dc::air
