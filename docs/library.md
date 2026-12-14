# The music library

The library `air_catalog` (namespace `dc::air`) connects Air to the shared DeckCast music library (`dc_library`). The header is `libs/catalog/include/deckcast/air/catalog.hpp`.

## 1 Database

At start, Air finds the database with the profile of the suite (`dc::db::find_profile()`):

1. the connection string in the variable `DECKCAST_DATABASE`,
2. the profile file in the variable `DECKCAST_DATABASE_PROFILE`,
3. the profile file of the user, then the profile file for all users,
4. the default SQLite file `deckcast.sqlite` in the user data folder.

Thus Air, Floor, Ripper and Label use the same tracks. When the database does not open, Air starts with an empty library in memory and writes the error to the standard error output. With `--demo`, Air does not open the database.

## 2 Tracks

`Catalog::tracks()` gives each track of the library as an Air `Track`:

| Air field | Library data |
| --- | --- |
| `id` | The track ID. |
| `title`, `artist`, `album` | The tags. |
| `category` | The grouping tag. When the grouping is empty, the genre. |
| `kind` | The genre "Jingle", "Station ID", "Promo", "Advert", "Commercial", "Sweeper" or "Voice track" gives that kind. Other genres give a song. |
| `file` | The path. |
| `duration_ms` | The length. |

## 3 Markers

Air keeps its four markers as cues of the track. The other programs can read them.

| Marker | Cue |
| --- | --- |
| Cue in | The `load` cue. |
| End of the intro | A `memory` cue with the name "Intro". |
| Outro | The `fade_out` cue. |
| Cue out | A `memory` cue with the name "Cue out". |

A marker with the value 0 has no cue. A save replaces only these cues. The hot cues, the loops and the other memory cues stay.

## 4 Changes

| Function | Effect |
| --- | --- |
| `add_file(path)` | Reads the tags of the file and adds it to the library, or reads them again when the file changed. |
| `save(track)` | Writes the title, the artist, the album, the category and the markers in one transaction. A category that is the same as the genre does not go into an empty grouping. |
| `record_play(track, time)` | Adds a play to Air's play log. See section 5. |
| `plays_since(time, limit)` | Gives Air's plays at or after the time, oldest first. |
| `play_stats(id)` | Gives how many times Air played a track, and the last play. |
| `search(text)` | Gives the IDs of the tracks that agree with the text. |

The library records each change in the change log of the database, with the origin "air".

## 5 Playout statistics

Each program of the suite keeps its playout statistics separate. Air does not change the play count, the last play or the play history of the shared library. Thus the plays of Floor or of a listener in a different program have no effect on Auto DJ, and the plays of Air have no effect on the other programs.

Air keeps its plays in its own table `air_play` (schema module `air`, version 1) in the same database. Air migrates the table when it opens the database. Each row has:

| Column | Contents |
| --- | --- |
| `track_id` | The library ID, or NULL for an item that is not in the library, for example a cart. |
| `played_at_ms` | When the item went on air, in milliseconds since 1970. |
| `title`, `artist`, `album`, `category` | The data of the item at the time of the play. |
| `kind` | The kind of the item: 0 song, 1 jingle, 2 promo, 3 advert, 4 sweeper, 5 voice track. |
| `request`, `requested_by` | 1 and the name of the listener for a request. |

At start, the window reads Air's plays of the longest separation rule (6 hours by default) into the history of the rotation. Thus the separation rules continue after a restart.
