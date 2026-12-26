# The playout engine

The library `air_engine` (namespace `dc::air`) has the playout engine of Air. The headers are in `libs/engine/include/deckcast/air`.

## 1 Tracks

A `Track` is one item that Air can play: a song, a jingle, a promotion, an advert, a sweeper or a voice track. All times are in milliseconds from the start of the file.

| Field | Meaning |
| --- | --- |
| `cue_in_ms` | Play starts here. |
| `intro_ms` | The end of the intro, for talk over. 0 means no intro. |
| `outro_ms` | The start of the outro. The next item can start here. 0 means not set. |
| `cue_out_ms` | Play stops here. 0 means the end of the file. |
| `keep_file` | The file ID on DeckCast Keep, when the media server knows the file. |

When `duration_ms` is 0, the studio reads the length from the file when it loads the item.

The library keeps the markers as cues. See [library.md](library.md).

## 2 Decks and the program bus

The studio has three decks. Each deck is a core `Player`.

| Deck | Use |
| --- | --- |
| Deck A and deck B | The program. One deck is on air. The other deck has the next item. |
| Aux deck | Carts. A cart plays over the program. |

`ProgramBus` mixes the three decks on the audio thread:

1. It renders each deck into its own buffer.
2. It multiplies each deck by its fader, its transition gain and, for decks A and B, the duck gain.
3. It adds the decks into the output, and meters each deck and the output.

Each gain moves in a straight line from the start to the end of a block, so a gain change does not click. The transition gains are sample-accurate. When a cart plays, decks A and B go to the duck gain (0.5 by default).

## 3 Transitions

| Mode | Effect |
| --- | --- |
| Cut | The next item starts when the item on air stops. There is no overlap. |
| Linear | The gains move in straight lines during the overlap. The level drops a little at the middle. |
| Smooth | Equal-power gains. The total level stays the same during the overlap. This is the default. |

The transition point of an item is its outro marker, when the item has one and the setting permits it. Otherwise, it is the end of play minus the length of the overlap (4 seconds by default). For the cut mode, it is the end of play.

### 3.1 The gap killer

The gap killer (`gap_killer.hpp`) removes the silence at the start and at the end of an item. The loader thread runs `find_gaps()` when it opens the file:

1. It reads the first `max_lead_ms` of the audio (3 seconds by default) and finds the first frame with a level above `threshold_db` (-48 dBFS by default).
2. It reads the last `max_tail_ms` (10 seconds by default) and finds the last frame above the threshold.
3. It seeks the reader back to frame 0.

`apply_gaps()` then sets the cue in and the cue out of the item. A marker that is already set stays. Thus a marker from the song information editor always wins. When the gaps are longer than the item, there is no change.

The settings are in the group `gap_killer` of the settings file, and in the Auto DJ view.

## 4 The queue

`Queue` holds the items that play next. Each item has a key that does not change when the item moves. `start_times_ms()` gives the start time of each item from the transition points. The window shows these times in the Starts column.

## 5 Auto DJ

With Auto DJ on, the studio:

1. Puts the next item on the other deck while an item plays. The next item is the first item of the queue. When the queue is empty, the rotation picks a song from the library.
2. Starts the next item at the transition point of the item on air.
3. Starts the next item at once when no item is on air.

`Rotation` is in the `dc_broadcast` library of core, so Roll and Backline pick in the same way. `Studio::set_library()` gives it the library, and it makes an index. It picks a song in two steps:

1. It picks a category at random. A category with weight 4 plays about four times as often as a category with weight 1. A category with weight 0 does not play. Only categories that have an allowed song are in the choice.
2. In that category, it picks the allowed song that played least recently. Songs that never played come first, in random order.

A song is allowed when it obeys the separation rules:

| Rule | Default |
| --- | --- |
| The same artist | 45 minutes |
| The same title | 3 hours |
| The same album | Off |
| The same library item | 6 hours |

The rules ignore the case of ASCII letters. When no song is allowed, the rotation ignores the rules for one pick and takes the song that played least recently, so that the station does not go silent. The event log then shows a message.

When no song has a category with a weight, the studio ignores the weights for one pick, and the event log shows a message.

## 6 The studio

`Studio` controls the decks on the UI thread. Call `tick()` 20 to 60 times each second.

| Function | Effect |
| --- | --- |
| `cue(deck, track)` | The loader thread finds the file and opens it. `tick()` then loads it into the deck. |
| `play(deck)` | On deck A or B, the item goes on air with the transition. On the aux deck, the cart plays. |
| `start_next()` | The item on the other deck goes on air now. An empty deck first loads the next item. |
| `play_cart(track)` | The cart loads on the aux deck and plays at once. |
| `stop(deck)`, `pause(deck)`, `eject(deck)` | Stop and go back to the cue in point, pause, or remove the item. |
| `set_gap_killer(settings)` | Sets the gap killer for the next loads. |
| `take_played()` | Gives the items that went on air since the last call. The window logs them in the library. |

## 7 The clocks

`SegmentTimer` counts down one segment of a show, for example a talk break of 2 minutes. A negative remaining time is the overrun. `SegmentTimer`, `ms_to_top_of_hour()` and `format_clock()` are in the `dc_broadcast` library of core. They and `format_duration()` give the values of the studio clock.

## 8 Live talk

`LiveDesk` and `TalkBus` add the microphones, the guests and the broadcast delay to the program. See [live-talk.md](live-talk.md).

## 9 Benchmarks

`air_engine_bench` measures the hot paths. In a release build on a 4-core cloud computer, the program bus renders 256 stereo frames with a crossfade and a cart in about 4 µs, and the rotation picks from 20,000 songs in less than 1 µs. The index of 20,000 songs takes about 4 ms after each change of the library. The gap killer reads the ends of a 4-minute item in about 0.85 ms.

`air_catalog_bench` measures the library: Air reads 10,000 tracks with their cues in about 125 ms at start, a save of the song information takes about 50 µs, a play log takes about 11 µs, and Air reads 5,000 recent plays for the rotation in about 3.7 ms.
