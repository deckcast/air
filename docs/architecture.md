# Architecture of Air

## 1 Parts

| Part | Folder | Contents |
| --- | --- | --- |
| `air_engine` | `libs/engine` | The playout engine. It has no user interface. See [engine.md](engine.md). |
| `air_catalog` | `libs/catalog` | Air's part of the shared DeckCast music library: tracks and cue markers, and Air's own play log. See [library.md](library.md). |
| `air_app` and `deckcast-air` | `app` | The window program. See [window.md](window.md). |
| DeckCast core | `external/core` | The shared libraries of the suite, as a git submodule. |

The engine has no user interface, so that a later headless radio engine for DeckCast Backline can use the same code.

## 2 Core libraries

| Library | Use in Air |
| --- | --- |
| `dc_audio` | `Player` for each deck, `AudioOutput` for the sound card and the headphones, `AudioInput` and `InputBuffer` for the microphones, `open_file_reader` to read audio files with FFmpeg. |
| `dc_dsp` | The fade curves of the transitions, `PeakMeter` for the meters, and `StretchDelay` for the broadcast delay. |
| `dc_broadcast` | The rotation, the clocks, the length of the broadcast delay and the rules for the guests. |
| `dc_library`, `dc_db` | The shared music library database: tracks, tags, cues and the play history. |
| `dc_client` | The links to DeckCast Keep and DeckCast Backline: the settings, the token, the state and the errors. |
| `dc_net` | The HTTP client for these links. |
| `dc_ui` | The controls: the tables, the deck widgets and the meters. |
| `dc_app` | The program frame: the start of the program, the settings, the commands, the menus, the main window with its header, view tabs and status bar, and the question before the window closes. |

## 3 Threads

| Thread | Work |
| --- | --- |
| UI thread | The window, and the automation of the studio (`Studio::tick`), 30 times each second. The catalog (the music library database) is used only on this thread. |
| Audio thread | `TalkBus::render`: it calls `ProgramBus::render`, which mixes the decks, and adds the talk channels and the delay. It does not allocate, lock, wait or do I/O. |
| Threads of the inputs and the headphones | Each device has its own audio thread. An `InputBuffer` moves the audio to or from the audio thread of the program. |
| Loader thread of the studio | It finds the file of each item (`MediaResolver`) and opens it. A download from Keep runs here. The gap killer reads the ends of the file here. |
| Loader thread of each player | It reads the audio before it is necessary (core `Player`). |
| Check thread of the window | It asks Keep and Backline for their state each 30 seconds. |

The UI thread sends commands to the audio thread through a lock-free ring buffer and atomic values.

## 4 Standalone and connected modes

Air works in two modes. The window and its controls are the same in both modes.

| Mode | Where the audio plays | Use |
| --- | --- | --- |
| Standalone | The engine in the Air program, on this computer. | One studio computer. No server is necessary. |
| Connected | A playout engine on another computer: the radio engine of DeckCast Backline. | A station with a playout server. Air is the full front end of that engine. |

In connected mode, Air is not a remote viewer. Each control of Air operates the playout engine:

- The deck controls: play, pause, cue, stop, eject, start next, the transitions and the carts.
- The mix controls: the faders, the crossfader, the EQ and the gain of each deck.
- The live controls: the jog wheel (scratch and seek), the pitch fader, pitch bend, loops and hot cues, from the screen or from a DJ controller.

The engine does the transport and the time-stretch. Air sends each control event to the engine at once, on a low-latency link, and does not wait for the server. The engine sends back the deck positions, the waveforms and the meters, so the decks in Air move as the audio plays. Air never sends these events through the station server: it sends them directly to the engine.

On-air protection applies in the two modes. A bump of the jog wheel does not scratch the deck on air. Scratch and seek operate on the deck on air only when the presenter turns on performance mode. Otherwise the jog wheel operates only on the cued deck.

To give the two modes, the window uses one control interface for the engine. In standalone mode, the interface calls `Studio` directly. In connected mode, the interface sends the same commands to the remote engine. See [roadmap.md](roadmap.md).

## 5 Air in a station

When the station has DeckCast Backline, Air is its studio client. The station server holds the calendar, the library and the rundown. The playout engine plays them. When the station server or the network fails, the playout engine continues with its local copy of the rundown. See [connections.md](connections.md).
