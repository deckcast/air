# Connections

Air can connect to two DeckCast servers. Both are optional. Without them, Air plays local files and works on its own. Set them in **Tools › Connections**, a page of the settings window. The settings file keeps them (see [window.md](window.md)).

## 1 Media server: DeckCast Keep

DeckCast Keep knows where each asset file is, on all the storages of the station. Air uses the Keep HTTP API, version 1.

For each item, the loader thread finds the file in this order:

1. The local file of the track (`Track::file`), when it exists.
2. The path of the file on this computer: `POST /api/v1/resolve` with the host ID of this computer. Keep gives the path when this computer can read a replica.
3. A copy in the cache folder, from an earlier download.
4. A new download: `GET /api/v1/files/{id}/content` into the cache folder. Air then plays the copy.

| Setting | Meaning |
| --- | --- |
| Use the media server | Turns the connection on or off. |
| Address | The address of `keepd`, for example `https://keep.station.lan:8443`. |
| Token | A token with the `reader` role. Air sends it as `Authorization: Bearer`. |
| Host ID | The ID of this computer in Keep. Without it, Air does not ask for a path and downloads the file. |

The cache folder is `air/media-cache` in the user data folder. Each copy has the name `<file ID>.<extension>`.

The status bar shows the state of Keep from `GET /api/v1/status`, each 30 seconds.

## 2 Station server: DeckCast Backline

DeckCast Backline is the station server. It holds the calendar, the shows, the users, the library and the rundown of each channel. Air is the studio client: the decks play the items of the rundown, and a manual action of the presenter is a command to the local engine.

The rule: Air never waits for the server to stay on air. In standalone mode, Air plays from its own engine. In connected mode, the playout engine plays, and Air is its full front end, with the deck and mix controls and the live controls such as the jog wheel. Air sends these controls directly to the playout engine, not through the station server. See [architecture.md](architecture.md), section 4.

At this time, Backline has no API. Milestone 1 of Air has:

- The settings: address, studio token and channel.
- A state check: `GET /api/v1/status` with the token, each 30 seconds. The status bar shows Online, Offline or Off.

A later milestone adds the pushed rundown (into the queue), the commands, the now-playing events and the as-run log. It starts when Backline phase S1 has its REST and WebSocket API.

## 3 Security

The settings file keeps the tokens as text. The file is in the settings folder of the user. Do not share the file.
