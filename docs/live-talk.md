# Live talk

The Live talk view (Ctrl+3) is for shows with speech: the presenter, the guests and the callers. It has the broadcast delay, the talk mixer and the list of guests. The next item, the carts and the queue are also in the view.

![The Live talk view](images/live-talk-dark.png)

## 1 Set up the inputs

1. Open **Live › Live talk settings**.
2. For each talk channel, select the use: host microphone, guest or telephone line.
3. Type a name, for example `Host`. Each name is different.
4. Select the device, and the channel of the device. Channel 1 is the first input of the sound card. Two talk channels can use one device.
5. Select **Save**.

The mixer has six channels at most. On macOS, the system asks for the permission to use the microphone at the first connection.

When an input does not open, its channel shows "Not connected". After you connect the device, use **Live › Connect the inputs again**.

A guest or a telephone line must come from an input of a sound card now, for example from a telephone hybrid. Invite links and calls through the station server come later. See [roadmap.md](roadmap.md).

## 2 Talk mixer

| Control | Effect |
| --- | --- |
| Fader | The level on air. A double click sets 0 dB. The top is +10 dB. |
| Meter | The level of the input before the fader. It also shows the level while the channel is off. |
| ON AIR / Off | Puts the channel on air or takes it off. Ctrl+M does this for the first host microphone. |
| Listen | Lets you hear the channel in the headphones before it is on air. |

While a channel is on air, the music and the carts go down to the level in the settings (-12 dB by default). They come back when the last channel is off.

"Make the voice clear and even" turns on a high-pass filter at 80 Hz and a compressor for the channel. A limiter keeps the mix at 0 dBFS or less. Music without speech goes through it without a change.

## 3 Headphones

The headphones are a second output device. They get the show without the broadcast delay. Your own microphone is not in the headphones, because the sound card and the buffers make it late. Use the direct monitor of the sound card to hear your own voice.

When the delay is on, do not listen to the normal program output while you speak. It is late by the length of the delay.

## 4 Broadcast delay

The delay sends the program out some seconds late. When a person says bad words, **DUMP** removes the last seconds before they go on air.

| Control | Effect |
| --- | --- |
| Build | Builds the delay. The show plays a little slower, with the same pitch, until the delay has its full length. |
| DUMP | Removes the newest seconds. The audience hears the show continue at the present moment. The delay then builds again. Ctrl+K does the same. |
| Exit | Goes back to no delay. The show plays a little faster. |

"Safe" shows when one dump can remove its full time.

| Setting | Default | Limits |
| --- | --- | --- |
| Length | 20 s | 1 to 60 s |
| Dump | 7 s | 1 s to the length |
| Stretch | 4 % | 1 to 25 % |

At 4 %, 20 seconds of delay take 500 seconds to build. The delay is safe for a dump of 7 seconds after 175 seconds.

## 5 Guests and callers

| State | Meaning | Next step |
| --- | --- | --- |
| Not connected | The input has no device. | Connect the device. |
| Waits | The guest is connected, and nobody has spoken to the guest. | Use **Listen**, then **Ready**. |
| Ready | The guest can go on air. | **Put on air** |
| ON AIR | The audience hears the guest. | **Take off air** |

- A caller goes on air only when the delay is safe. You can turn this rule off in the settings.
- **Edit** sets the name and a note. The guest must not be on air.
- **Next guest** ends the visit. The next person on the same input starts as a new guest without a name.
- When the device of a guest on air stops, the guest is silent. The guest comes back on air when the device returns in 15 seconds. After that, the guest is off air.

## 6 Parts

| Part | Function |
| --- | --- |
| `TalkBus` | An `AudioSource` over the `ProgramBus`. It mixes the talk channels, makes the headphone mix, limits the level, and delays the program. |
| `TalkChannel` | One channel of the mixer: a core `Mixer` as the input, the voice processing, the meter and the gains. |
| `LiveDesk` | The control part. It opens the devices, runs `DelayControl`, and uses `GuestList` for the rules of the guests. |
| `TalkSettings` | The settings, with `check()`. |
| `LiveTalk` | The three panels of the window. |
| `TalkPage` | The page of the settings window. |

The audio goes through these steps:

1. `ProgramBus` renders the decks and the carts.
2. The talk-over gain changes the level in 0.3 seconds.
3. Each talk channel renders its `InputBuffer`, and adds the audio to the program mix and to the headphone mix.
4. The headphone mix goes into an `InputBuffer` for the second output device.
5. The limiter and the meter use the program mix.
6. `StretchDelay` delays the program mix.

The delay is the last step, so that a dump removes the speech and the music together. `LiveDesk::advance()` gives the length of `DelayControl` to the audio thread at each tick of the window. When the window does not tick for a short time, the length stays the same, and the dump still works.

An input adds approximately 50 ms, because the program output uses large buffers.

## 7 Settings file

The group `talk` of `air/settings.json` has these values. A group with a wrong value gives the default settings.

| Value | Contents |
| --- | --- |
| `inputs` | A list. Each input has `kind` (`host`, `guest` or `caller`), `name`, `device_id`, `device_name`, `first_channel` (from 0), `stereo`, `fader` (0 to 1, 0.75 is 0 dB) and `voice` |
| `delay_ms`, `dump_ms`, `stretch_percent` | The broadcast delay |
| `talk_over_gain` | The gain of the music under talk |
| `callers_need_delay` | The rule for the callers |
| `headphones`, `headphones_device_id`, `headphones_device_name` | The second output |

## 8 Benchmarks

`BM_TalkBus` renders 256 stereo frames, which is 5.3 ms of audio, with a delay of 1 second:

| Voices on air | Time |
| --- | --- |
| 0 | 16 µs |
| 1 | 37 µs |
| 6 | 70 µs |
