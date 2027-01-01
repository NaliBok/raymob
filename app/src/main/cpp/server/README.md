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
.\build-server\Release\nbapp_server.exe
```

Default ports are TCP 27570 for the session and UDP 27571 for LAN discovery.
`--port` changes the TCP port and uses the next UDP port for discovery. The
current in-game client uses the defaults 27570/27571; changing the server port
requires updating the client configuration as well. The world seed can be
fixed with `--seed`.

```text
nbapp_server --port 27570 --seed 2447447461
```

Open TCP 27570 and UDP 27571 in the local firewall.

## Protocol version 1

All TCP messages are ASCII lines terminated with LF. A line is limited to 512
bytes. The server accepts at most eight player slots.

Client sends:

- `HELLO|1|PlayerName` - join or resume a sleeping player by name.
- `INPUT|1|sequence|dx|dy|speed` - movement input; dx/dy are clamped to -1..1 and speed is clamped by the server to 80..320 world units per second.
- `PING|1` - keepalive.

Server sends:

- `WELCOME|1|playerId|worldSeed|x|y` - assigned player and spawn/resume position.
- `SNAP|1|tick|id,x,y,sleeping,name;...` - shared player positions.
- `PONG|1` - keepalive reply.
- `ERROR|reason` - rejected request.

World snapshots are sent at 20 Hz. Player movement is advanced on the server
from input and the client's current character movement speed, constrained to
80..320 world units per second. A disconnected player remains in
the shared snapshot as sleeping for five minutes and can resume by reconnecting
with the same sanitized player name. The simulation tick pauses while no
players are connected.

## In-game client

The portable C99 client is in `app/src/main/cpp/game/net_session.c` and is
included automatically by the active `game/*.c` build.

During play, tap the `LAN` indicator in the upper-right corner or press F2.
Enter an ASCII player name, press `SCAN`, then select a discovered server.
The game connects over TCP, sends movement input, applies the server's own
position from snapshots and draws other connected/sleeping players in the
world. The default discovery port is 27571 and the game port is 27570.

Dungeons remain local-only: joining from inside a dungeon and entering a
dungeon while connected are blocked so players are not silently split into
different dungeon instances. Disconnect before entering one.

## Current boundary

The server currently owns session membership, sleeping/rejoin slots, movement
and outdoor player positions. It does not yet own or replicate combat,
enemy AI/health, projectiles, loot, inventory, dungeon transitions or puzzles.
Those systems are still simulated locally on each client. The server state is
held in memory; stopping the dedicated server discards sleeping player slots.
The older C++ `game/network.cpp` belongs to the previous game implementation
and is intentionally not linked into the current Android build.
