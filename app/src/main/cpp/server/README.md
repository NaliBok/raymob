# NBAPP dedicated server

The dedicated server is a standalone C99 executable. It does not initialize raylib
or Android NativeActivity and can be built on Windows or Linux.

## Build

Linux:

```sh
cmake -S app/src/main/cpp/server -B build-server -DCMAKE_BUILD_TYPE=Release
cmake --build build-server --parallel
ctest --test-dir build-server --output-on-failure
./build-server/nbapp_server
```

Windows (Visual Studio Build Tools):

```powershell
cmake -S app/src/main/cpp/server -B build-server
cmake --build build-server --config Release
.`build-server`\Release\nbapp_server.exe
```

Default ports are TCP 27570 for the session and UDP 27571 for LAN discovery.
Both ports can be moved by setting `--port`; discovery uses the following UDP
port. The world seed can be fixed with `--seed`.

```text
nbapp_server --port 27570 --seed 2447447461
```

Open TCP 27570 and UDP 27571 in the local firewall.

## Protocol version 1

All TCP messages are ASCII lines terminated with LF. A line is limited to 512
bytes. The server accepts at most eight player slots.

Client sends:

- `HELLO|1|PlayerName` - join or resume a sleeping player by name.
- `INPUT|1|sequence|dx|dy` - movement input, where dx/dy are clamped to -1..1.
- `PING|1` - keepalive.

Server sends:

- `WELCOME|1|playerId|worldSeed|x|y` - assigned player and spawn/resume position.
- `SNAP|1|tick|id,x,y,sleeping,name;...` - shared player positions.
- `PONG|1` - keepalive reply.
- `ERROR|reason` - rejected request.

World snapshots are sent at 20 Hz. Player movement is advanced on the server
from input, at 190 world units per second. A disconnected player remains in
the shared snapshot as sleeping for five minutes and can resume by reconnecting
with the same sanitized player name. The simulation tick pauses while no
players are connected.

## Current boundary

This is the first dedicated-session transport layer: LAN discovery, capacity,
join/resume, server-side movement and player snapshots are implemented. It is
not yet wired to the active C99 game client, and combat, enemies, loot and
dungeon state are not authoritative or replicated by this server yet. The
older C++ `game/network.cpp` belongs to the previous game implementation and
is intentionally not linked into the current Android build.
