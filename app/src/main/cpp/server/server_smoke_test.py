#!/usr/bin/env python3
import socket
import subprocess
import sys
import time


def read_line(sock, state, timeout=2.0):
    deadline = time.monotonic() + timeout
    while b"\n" not in state["buffer"]:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("timed out waiting for a server line")
        sock.settimeout(remaining)
        chunk = sock.recv(4096)
        if not chunk:
            raise ConnectionError("server closed the connection")
        state["buffer"] += chunk
    line, state["buffer"] = state["buffer"].split(b"\n", 1)
    return line.decode("ascii", errors="strict").rstrip("\r")


def next_snapshot(sock, state, timeout=2.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = read_line(sock, state, deadline - time.monotonic())
        if line.startswith("SNAP|1|"):
            return line
    raise TimeoutError("no world snapshot received")


def connect_player(port, name):
    sock = socket.create_connection(("127.0.0.1", port), timeout=2.0)
    state = {"buffer": b""}
    sock.sendall(("HELLO|1|" + name + "\n").encode("ascii"))
    line = read_line(sock, state)
    if line.startswith("ERROR|"):
        return sock, state, line
    fields = line.split("|")
    assert len(fields) == 6 and fields[0] == "WELCOME", line
    assert fields[1] == "1", line
    return sock, state, {
        "id": int(fields[2]),
        "seed": int(fields[3]),
        "x": float(fields[4]),
        "y": float(fields[5]),
    }


def snapshot_players(line):
    fields = line.split("|", 3)
    assert len(fields) == 4, line
    players = {}
    if fields[3]:
        for entry in fields[3].split(";"):
            player_id, x, y, sleeping, name = entry.split(",", 4)
            players[int(player_id)] = {
                "x": float(x),
                "y": float(y),
                "sleeping": int(sleeping),
                "name": name,
            }
    return int(fields[2]), players


def main():
    executable = sys.argv[1]
    port = 28470
    discovery_port = port + 1
    process = subprocess.Popen(
        [executable, "--port", str(port), "--seed", "777"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
    )
    sockets = []
    try:
        deadline = time.monotonic() + 5.0
        while time.monotonic() < deadline:
            try:
                probe = socket.create_connection(("127.0.0.1", port), timeout=0.1)
                probe.close()
                break
            except OSError:
                time.sleep(0.05)
        else:
            raise RuntimeError("server did not start")

        # UDP LAN discovery is independent from the TCP gameplay socket.
        discovery = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        discovery.settimeout(1.0)
        discovery.sendto(b"NBAPP_DISCOVER|1", ("127.0.0.1", discovery_port))
        response, _ = discovery.recvfrom(256)
        assert response.decode("ascii") == "NBAPP_SERVER|1|28470|0|8|RAYMOB"
        discovery.close()

        # Exercise the actual C99 game client before filling the eight slots.
        if len(sys.argv) > 2:
            subprocess.run([sys.argv[2]], check=True, timeout=8.0)
            time.sleep(0.1)

        players = []
        for index in range(8):
            sock, state, welcome = connect_player(port, "Player" + str(index))
            assert isinstance(welcome, dict), welcome
            sockets.append(sock)
            players.append((sock, state, welcome))

        # Wait until all eight players are included in authoritative snapshots.
        tick, view = snapshot_players(next_snapshot(players[0][0], players[0][1]))
        deadline = time.monotonic() + 2.0
        while len(view) != 8 and time.monotonic() < deadline:
            tick, view = snapshot_players(next_snapshot(players[0][0], players[0][1]))
        assert len(view) == 8, view

        ninth, ninth_state, rejection = connect_player(port, "Player9")
        assert rejection == "ERROR|SERVER_FULL", rejection
        ninth.close()

        first_sock, first_state, first_welcome = players[0]
        first_sock.sendall(b"INPUT|1|1|1|0|190\n")
        moved = None
        deadline = time.monotonic() + 2.0
        while time.monotonic() < deadline:
            tick, view = snapshot_players(next_snapshot(first_sock, first_state))
            if first_welcome["id"] in view:
                moved = view[first_welcome["id"]]
                if moved["x"] > first_welcome["x"] + 15.0:
                    break
        assert moved is not None and moved["x"] > first_welcome["x"] + 15.0, moved

        # Stop on the server and capture the settled position before disconnect.
        first_sock.sendall(b"INPUT|1|2|0|0|190\n")
        for _ in range(3):
            tick, view = snapshot_players(next_snapshot(first_sock, first_state))
            moved = view[first_welcome["id"]]

        # A disconnected character remains visible as sleeping and keeps its ID.
        first_sock.close()
        sockets.remove(first_sock)
        other_sock, other_state, _ = players[1]
        sleeping = None
        deadline = time.monotonic() + 2.0
        while time.monotonic() < deadline:
            tick, view = snapshot_players(next_snapshot(other_sock, other_state))
            sleeping = view.get(first_welcome["id"])
            if sleeping is not None and sleeping["sleeping"] == 1:
                break
        assert sleeping is not None and sleeping["sleeping"] == 1, sleeping

        rejoined, rejoined_state, rejoined_welcome = connect_player(port, "Player0")
        sockets.append(rejoined)
        assert rejoined_welcome["id"] == first_welcome["id"], rejoined_welcome
        assert abs(rejoined_welcome["x"] - moved["x"]) < 4.0, rejoined_welcome

        # No connected players means the shared world tick stops advancing.
        current_tick, _ = snapshot_players(next_snapshot(rejoined, rejoined_state))
        for sock in sockets:
            sock.close()
        sockets.clear()
        time.sleep(0.2)

        resumed, resumed_state, resumed_welcome = connect_player(port, "Player0")
        sockets.append(resumed)
        assert resumed_welcome["id"] == first_welcome["id"]
        resumed_tick, _ = snapshot_players(next_snapshot(resumed, resumed_state))
        assert resumed_tick - current_tick <= 2, (current_tick, resumed_tick)

        print("server_smoke_test passed: discovery, 8 slots, movement, sleeping rejoin, paused world")
        return 0
    finally:
        for sock in sockets:
            try:
                sock.close()
            except OSError:
                pass
        process.terminate()
        try:
            process.wait(timeout=3.0)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=3.0)
        if process.returncode not in (0, -15, 143):
            error = process.stderr.read().decode("utf-8", errors="replace")
            print(error, file=sys.stderr)
            raise RuntimeError("dedicated server exited unexpectedly")


if __name__ == "__main__":
    raise SystemExit(main())
