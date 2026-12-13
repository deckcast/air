# Architecture of Air

## 1 Parts

| Part | Folder | Contents |
| --- | --- | --- |
| `air_engine` | `libs/engine` | The playout engine. It has no user interface. See [engine.md](engine.md). |
| `air_app` and `deckcast-air` | `app` | The window program. See [window.md](window.md). |
| DeckCast core | `external/core` | The shared libraries of the suite, as a git submodule. |

The engine has no user interface, so that a later headless radio engine for DeckCast Backline can use the same code.

## 2 Core libraries

| Library | Use in Air |
| --- | --- |
| `dc_audio` | `Player` for each deck, `AudioOutput` for the sound card, `open_file_reader` to read audio files with FFmpeg. |
| `dc_dsp` | The fade curves of the transitions, and `PeakMeter` for the meters. |
| `dc_net` | The HTTP client for DeckCast Keep and DeckCast Backline. |
| `dc_ui` | The window, the menus, the tables, the deck widgets and the meters. |

## 3 Threads

| Thread | Work |
| --- | --- |
| UI thread | The window, and the automation of the studio (`Studio::tick`), 30 times each second. |
| Audio thread | `ProgramBus::render`: it mixes the decks. It does not allocate, lock, wait or do I/O. |
| Loader thread of the studio | It finds the file of each item (`MediaResolver`) and opens it. A download from Keep runs here. |
| Loader thread of each player | It reads the audio before it is necessary (core `Player`). |
| Check thread of the window | It asks Keep and Backline for their state each 30 seconds. |

The UI thread sends commands to the audio thread through a lock-free ring buffer and atomic values.

## 4 Air in a station

When the station has DeckCast Backline, Air is its studio client. Air always plays from its own engine on the studio computer, so a failure of the server or the network does not stop the audio. See [connections.md](connections.md).
