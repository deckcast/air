// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// The schema of Air's own tables in the shared database, for each back end. The play log of the library
// (play_log, with the program "air") holds each play of Air and its statistics. The table air_play adds
// the radio data of each play: the category, the kind of item and the request. It refers to the play by
// its ID without a foreign key, because the library is a different module with its own versions.

#include <deckcast/air/catalog.hpp>

namespace dc::air {

namespace {

/// The description of version 1, for the migration log.
constexpr std::string_view v1_text = "Air: the radio data of each play";

/// Version 1 for SQLite.
constexpr std::string_view sqlite_v1 = R"sql(
CREATE TABLE air_play (
    play_id INTEGER PRIMARY KEY,
    category TEXT NOT NULL DEFAULT '',
    kind INTEGER NOT NULL DEFAULT 0,
    request INTEGER NOT NULL DEFAULT 0,
    requested_by TEXT NOT NULL DEFAULT ''
);
)sql";

/// Version 1 for MySQL and MariaDB. It is safe to run again, because DDL commits on MySQL.
constexpr std::string_view mysql_v1 = R"sql(
CREATE TABLE IF NOT EXISTS air_play (
    play_id BIGINT PRIMARY KEY,
    category VARCHAR(200) NOT NULL DEFAULT '',
    kind INT NOT NULL DEFAULT 0,
    request INT NOT NULL DEFAULT 0,
    requested_by TEXT NOT NULL DEFAULT ('')
) ENGINE = InnoDB DEFAULT CHARSET = utf8mb4;
)sql";

/// Version 1 for PostgreSQL.
constexpr std::string_view postgresql_v1 = R"sql(
CREATE TABLE air_play (
    play_id BIGINT PRIMARY KEY,
    category TEXT NOT NULL DEFAULT '',
    kind INT NOT NULL DEFAULT 0,
    request INT NOT NULL DEFAULT 0,
    requested_by TEXT NOT NULL DEFAULT ''
);
)sql";

/// Version 1 for SQL Server.
constexpr std::string_view sqlserver_v1 = R"sql(
CREATE TABLE air_play (
    play_id BIGINT PRIMARY KEY,
    category NVARCHAR(200) NOT NULL DEFAULT '',
    kind INT NOT NULL DEFAULT 0,
    request INT NOT NULL DEFAULT 0,
    requested_by NVARCHAR(MAX) NOT NULL DEFAULT ''
);
)sql";

/// Version 1 for Firebird. A row holds at most 64 KiB, so the texts have a length.
constexpr std::string_view firebird_v1 = R"sql(
CREATE TABLE air_play (
    play_id BIGINT PRIMARY KEY,
    category VARCHAR(200) DEFAULT '' NOT NULL,
    kind INT DEFAULT 0 NOT NULL,
    request INT DEFAULT 0 NOT NULL,
    requested_by VARCHAR(480) DEFAULT '' NOT NULL
);
)sql";

constexpr db::Migration sqlite_steps[] = {{1, v1_text, sqlite_v1}};
constexpr db::Migration mysql_steps[] = {{1, v1_text, mysql_v1}};
constexpr db::Migration postgresql_steps[] = {{1, v1_text, postgresql_v1}};
constexpr db::Migration sqlserver_steps[] = {{1, v1_text, sqlserver_v1}};
constexpr db::Migration firebird_steps[] = {{1, v1_text, firebird_v1}};

}  // namespace

/// Gives the steps of the back end. Each list ends at catalog_schema_version.
std::span<const db::Migration> catalog_schema(db::Backend backend) noexcept {
    switch (backend) {
        case db::Backend::mysql: return mysql_steps;
        case db::Backend::postgresql: return postgresql_steps;
        case db::Backend::sqlserver: return sqlserver_steps;
        case db::Backend::firebird: return firebird_steps;
        case db::Backend::sqlite: break;
    }
    return sqlite_steps;
}

}  // namespace dc::air
