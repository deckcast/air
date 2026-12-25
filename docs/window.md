# The window program

`deckcast-air` is the window program of Air.

## 1 Views

The header has a tab for each view. Each view is a set of panels for one task of the presenter.

| View | Shortcut | Contents |
| --- | --- | --- |
| Auto DJ | Ctrl+1 | The Auto DJ switch, the transition and the state of the rotation. |
| Requests and decks | Ctrl+2 | Decks A and B, the transition, the aux deck with the cart pads, the queue with the requests, and the library. |
| Live talk | Ctrl+3 | The broadcast delay, the talk mixer, the guests and calls, the next item, the carts and the queue. See [live-talk.md](live-talk.md). |
| Vinyl | Ctrl+4 | Not ready. Milestone 7 adds two DJ decks as in DeckCast Floor. |

On macOS, use Command in place of Ctrl. The core toolkit does not give the function keys yet, so F1 to F4 do not switch the views. A later version of core adds them.

### 1.1 Panels

You can change each view:

- To move a panel, drag the dots at the left of its title. On a different panel, the two panels change places.
- To change the size of a panel, drag the space between two panels.
- To show or hide a panel, use the menu **Window**. A panel can be in more than one view.
- To stop all changes, use **Window › Lock layout** (Ctrl+L). Do this before a live show.
- To get the first layout back, use **Window › Reset layout**.
- To make, copy, rename, move or delete views, use **View › Edit views**.

When a panel is too small for its contents, it scrolls. Air saves the layout in `air/layout.json`. The [guide of core](https://github.com/deckcast/core/blob/main/docs/modules/app.md#movable-panels) gives the keys and the format of the file.

![The Requests and decks view, dark theme](images/requests-and-decks-dark.png)

## 2 Header

| Item | Meaning |
| --- | --- |
| Segment | The time that is left in the segment. "Over" shows the overrun. Start a segment in **Studio › Start a segment**. |
| Top of hour | The time to the next full hour. |
| Clock | The local time. |
| Auto DJ | Turns Auto DJ on or off (Ctrl+D). |
| Delay | The length of the broadcast delay. It shows only while there is a delay. |
| MIC LIVE | A host microphone is on air. |
| ON AIR | An item of deck A or B plays on air. |

In a narrow window, or with a larger size of the text, the header hides the top of the hour first, then the name of the program, then the segment. With many views, it can also hide the tabs. The menu **View** and the hot keys still show each view then. The ON AIR mark always shows.

## 3 Menus

| Menu | Commands |
| --- | --- |
| File | Add files to the library (Ctrl+O), Add carts, Settings, Quit (Ctrl+Q) |
| Edit | Remove from the queue (Delete), Clear the queue, Song information (Ctrl+I) |
| View | The views (Ctrl+1 to Ctrl+9), Next view (Ctrl+Tab), Previous view (Ctrl+Shift+Tab), Edit views, Theme: Same as the system, Dark, Light, Swap dark and light (Ctrl+Shift+D) |
| Studio | Start next (Ctrl+N), Auto DJ on or off (Ctrl+D), Start a segment, Stop the segment, the three transitions. A check mark shows the present transition |
| Live | Microphone on or off (Ctrl+M), Dump (Ctrl+K), Build the broadcast delay, Exit the broadcast delay, Connect the inputs again, Live talk settings |
| Tools | Connections |
| Window | The panels, Lock layout (Ctrl+L), Reset layout |
| Help | About DeckCast Air |

The Delete key removes the selected items only when the queue table has the focus. A shortcut does nothing while a menu or a dialog is open.

## 4 Library

At start, the window reads the tracks of the shared DeckCast music library. See [library.md](library.md).

**File › Add files to the library** adds audio files and folders to the shared library. The library reads their tags. When there is no library database, a file name "Artist - Title.ext" gives the artist and the title, and the items stay in memory.

Each item that goes on air goes into the play log of the library for the program Air. The play counts of the other programs do not change. See [library.md](library.md), section 5.

### 4.1 Song information

**Edit › Song information** (Ctrl+I), or the **Edit** button below the library, opens the editor for the selected item. It has the title, the artist, the album, the category and the four markers: cue in, end of the intro, outro and cue out. Type a marker in seconds, for example `12.5` or `1:02.25`. An empty field means that the marker is not set.

**Save** checks the markers:

- Each marker is in the file.
- The cue out is after the cue in.
- The end of the intro is after the cue in.
- The outro is after the cue in and before the cue out.

Then it writes the library, and it changes the item in the library table and in the queue. The requests in the queue stay.

![The song information editor](images/song-information-light.png)

### 4.2 Transition editor and gap killer

The Auto DJ view has the transition editor: the mode (cut, linear or smooth), the length of the overlap from 0 to 15 seconds, the outro markers on or off, and a plot of the fade curve. The gap killer panel turns the gap killer on or off and sets the level of silence, from -72 dBFS to -24 dBFS. Air saves each change in the settings file at once.

![The Auto DJ view](images/auto-dj-light.png)

### 4.3 Settings

**File › Settings** opens the settings window.

| Page | Contents |
| --- | --- |
| Appearance | Dark or light mode, the accent color, and the size of the text and the controls |
| Live talk | The broadcast delay, the headphones and the inputs of the talk mixer. **Live › Live talk settings** opens this page. See [live-talk.md](live-talk.md). |
| Connections | The media server and the station server. **Tools › Connections** opens this page. See [connections.md](connections.md). |
| Hot keys | The hot key of each command in the menus. Click a hot key and press the new key. Backspace removes it |

**Save** checks all pages. When an input has a problem, the window stays open and saves nothing. A larger size gives the views less space.

## 5 Options

| Option | Effect |
| --- | --- |
| `--demo` | Use a demo library of tones and demo carts, and not the shared music library. |
| `--dark`, `--light` | Use this theme for this run. Without it, Air uses the dark or light mode of the system. |
| `--screenshot FILE` | Draw the window with the demo library into a PNG file, and stop. |
| `--view N` | With `--screenshot`: show view N (1 to 4). |
| `--talk-settings` | With `--screenshot`: show the settings of the Live talk view. |
| `--song-info` | With `--screenshot`: show the song information editor. |
| `--version` | Write the version, the licence and the components, and stop. |
| `--licenses` | Write the licence texts and the notices, and stop. |

## 6 Settings file

`air/frame.json` in the user settings folder keeps the choices of the pages Appearance and Hot keys, and `air/layout.json` keeps the views and their panels. All other settings are in `air/settings.json`.

The file is `air/settings.json` in the user settings folder. It has these groups:

| Group | Contents |
| --- | --- |
| `crossfade` | `mode` (`cut`, `linear` or `smooth`), `duration_ms`, `use_outro_markers` |
| `auto_dj` | `weights` (a list of `category` and `weight`), `artist_ms`, `title_ms`, `album_ms`, `track_ms` |
| `gap_killer` | `enabled`, `threshold_db`, `max_lead_ms`, `max_tail_ms` |
| `duck_gain` | The gain of decks A and B under a cart |
| `talk` | The Live talk view. See [live-talk.md](live-talk.md). |
| `keep` | The media server. See [connections.md](connections.md). |
| `backline` | The station server. See [connections.md](connections.md). |
