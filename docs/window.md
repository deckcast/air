# The window program

`deckcast-air` is the window program of Air.

## 1 Views

The header has a tab for each view. Each view is a layout for one task of the presenter.

| View | Shortcut | Contents |
| --- | --- | --- |
| Auto DJ | Ctrl+1 | The Auto DJ switch, the transition and the state of the rotation. |
| Requests and decks | Ctrl+2 | Decks A and B, the transition, the aux deck with the cart pads, the queue with the requests, and the library. |
| Live talk | Ctrl+3 | Not ready. Milestone 4 adds the mic, guests and calls. |
| Vinyl | Ctrl+4 | Not ready. Milestone 7 adds two DJ decks as in DeckCast Floor. |

On macOS, use Command in place of Ctrl. The core toolkit does not give the function keys yet, so F1 to F4 do not switch the views. A later version of core adds them.

![The Requests and decks view, dark theme](images/requests-and-decks-dark.png)

## 2 Header

| Item | Meaning |
| --- | --- |
| Segment | The time that is left in the segment. "Over" shows the overrun. Start a segment in **Studio › Start a segment**. |
| Top of hour | The time to the next full hour. |
| Clock | The local time. |
| Auto DJ | Turns Auto DJ on or off (Ctrl+D). |
| ON AIR | An item of deck A or B plays on air. |

## 3 Menus

| Menu | Commands |
| --- | --- |
| File | Add files to the library (Ctrl+O), Add carts, Quit (Ctrl+Q) |
| Edit | Remove from the queue, Clear the queue |
| View | The four views (Ctrl+1 to Ctrl+4) |
| Studio | Start next (Ctrl+N), Auto DJ on or off (Ctrl+D), Start a segment, Stop the segment, the three transitions |
| Tools | Connections |
| Help | About DeckCast Air |

## 4 Library

**File › Add files to the library** adds audio files and folders. A file name "Artist - Title.ext" gives the artist and the title. The library is in memory in milestone 1. Milestone 2 uses the shared DeckCast library database.

## 5 Options

| Option | Effect |
| --- | --- |
| `--demo` | Use a demo library of tones and demo carts. |
| `--dark` | Use the dark theme. |
| `--screenshot FILE` | Draw the window with the demo library into a PNG file, and stop. |
| `--view N` | With `--screenshot`: show view N (1 to 4). |
| `--version` | Write the version, the licence and the components, and stop. |

## 6 Settings file

The file is `air/settings.json` in the user settings folder. It has these groups:

| Group | Contents |
| --- | --- |
| `crossfade` | `mode` (`cut`, `linear` or `smooth`), `duration_ms`, `use_outro_markers` |
| `auto_dj` | `weights` (a list of `category` and `weight`), `artist_ms`, `title_ms`, `album_ms`, `track_ms` |
| `duck_gain` | The gain of decks A and B under a cart |
| `keep` | The media server. See [connections.md](connections.md). |
| `backline` | The station server. See [connections.md](connections.md). |
