#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run every Snowline check: the vendored receiver hashes, the C unit tests
and the simulator replays with their expected end states.

    python3 projects/snowline/tests/run_tests.py            # everything
    python3 projects/snowline/tests/run_tests.py --no-sim   # skip the replays

Replays run `mosaico.py game sim` from the workspace root (two folders above
the project). A replay with a packet script sets PAD_RX_SCRIPT for the Host
receiver stand-in; the script's player assertions stop the run on a mismatch.
"""
import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

PROJECT = Path(__file__).resolve().parent.parent
WORKSPACE = PROJECT.parent.parent
CFLAGS = ["-std=c11", "-Wall", "-Wextra", "-Werror"]

UNIT_TESTS = [
    ("model_test", ["-Icomponents/app_game/include", "tests/model_test.c", "components/app_game/app_game.c"]),
    ("avalanche_test", ["-Icomponents/app_game/include", "tests/avalanche_test.c"]),
    ("tandem_test", ["-Icomponents/app_game/include", "tests/tandem_test.c", "components/app_game/app_game.c"]),
    ("pad_input_test", ["tests/pad_input_test.c", "components/pad_rx/pad_rx_core.c",
                        "components/app_pad/pad_packet.c", "components/app_game_runtime/pad_input.c",
                        "components/app_game/app_game.c"]),
    ("pad_packet_test", ["-Icomponents/app_pad/include", "tests/pad_packet_test.c",
                         "components/app_pad/pad_packet.c"]),
]

# (scenario, frames, packet script or None, expected end state subset)
REPLAYS = [
    ("weave_and_crash", 2400, None, {"phase": "over", "score": 0, "tick": 2400, "state_hash": "de83af32"}),
    ("tilt_and_pause", 240, None, {"phase": "menu", "tilt": False, "tick": 20, "state_hash": "c2e3d07c"}),
    ("steer_and_jump", 240, None, {"phase": "play", "skier_x": 327, "state_hash": "f5b7d816"}),
    ("ramp_and_spin", 600, None, {"phase": "play", "score": 35, "spins": 1, "state_hash": "f7804046"}),
    ("skiers_and_dogs", 900, None, {"phase": "play", "score": 30, "gates": 3, "state_hash": "da201981"}),
    ("avalanche_outrun", 2000, None, {"phase": "play", "score": 145, "avalanches": 1, "state_hash": "f97f5396"}),
    ("avalanche_rescue", 2000, None, {"phase": "play", "score": 145, "avalanches": 1, "state_hash": "45d5328a"}),
    ("avalanche_buried", 1800, None, {"phase": "over", "buried": True, "best": 80, "state_hash": "36263cda"}),
    # CH cycles 1, 6, 11 on the title card and 11, 1 in the pause menu, and is kept after quitting.
    ("channel_button", 100, None, {"phase": "menu", "pad": True, "tilt": True, "channel": 6,
                                   "state_hash": "8d59dc12"}),
    # One joystick: joins with A, A starts, the stick steers, A jumps, START pauses.
    ("joystick_solo", 95, "solo.txt", {"phase": "play", "paused": True, "p1": "connected", "p2": "empty",
                                       "skier_x": 464, "state_hash": "93469bd4"}),
    # Two joysticks join on the title (a third is ignored), P1's A starts, P1 steers and P2 jumps,
    # P1's A doesn't jump, P2 reboots and P1's A jumps after 1 s, P2 rejoins and jumps, a third
    # joystick can't join during the run, and P2's START pauses.
    ("two_joysticks", 290, "two_players.txt", {"phase": "play", "paused": True, "jumps": 3, "p1": "connected",
                                               "p2": "connected", "p1_role": "steer", "p2_role": "jump",
                                               "state_hash": "9612b1e1"}),
    # P2's A starts; P1 goes silent and after 1 s P2's stick steers right; P1 comes back and steers left.
    ("two_joysticks", 165, "p1_drop.txt", {"phase": "play", "skier_x": 272, "p1_role": "steer", "p2_role": "jump",
                                           "state_hash": "e07088db"}),
]


def check_vendored():
    manifest = PROJECT / "components/pad_rx/pad_rx.sha256"
    bad = []
    for line in manifest.read_text().splitlines():
        digest, name = line.split()
        if hashlib.sha256((PROJECT / name).read_bytes()).hexdigest() != digest:
            bad.append(name)
    if bad:
        sys.exit(f"vendored receiver files differ from pad_rx.sha256: {', '.join(bad)}")
    print("vendored receiver: ok")


def run_unit_tests(build):
    for name, args in UNIT_TESTS:
        exe = build / name
        subprocess.run(["cc", *CFLAGS, *args, "-lm", "-o", str(exe)], cwd=PROJECT, check=True)
        result = subprocess.run([str(exe)], cwd=PROJECT, capture_output=True, text=True)
        if result.returncode != 0:
            sys.exit(f"{name} failed:\n{result.stdout}{result.stderr}")
        print(f"{name}: ok")


def run_replays(build):
    failures = 0
    for scenario, frames, script, expected in REPLAYS:
        label = f"{scenario} + {script}" if script else scenario
        state_file = build / f"{scenario}-{script or 'touch'}.state.json"
        env = dict(os.environ)
        env.pop("PAD_RX_SCRIPT", None)
        if script:
            env["PAD_RX_SCRIPT"] = str(PROJECT / "tests/pad_rx_scripts" / script)
        cmd = [sys.executable, "mosaico.py", "game", "sim", "--project", str(PROJECT), "--headless",
               "--frames", str(frames), "--scenario", str(PROJECT / "tests" / f"{scenario}.json"),
               "--state-output", str(state_file)]
        result = subprocess.run(cmd, cwd=WORKSPACE, env=env, capture_output=True, text=True)
        if result.returncode != 0:
            print(f"{label}: simulator failed\n{result.stdout[-2000:]}{result.stderr[-2000:]}")
            failures += 1
            continue
        state = json.loads(state_file.read_text())
        wrong = {k: (v, state.get(k)) for k, v in expected.items() if state.get(k) != v}
        if wrong:
            print(f"{label}: unexpected end state (expected, got): {wrong}")
            failures += 1
        else:
            print(f"{label}: ok")
    if failures:
        sys.exit(f"{failures} replay(s) failed")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--no-sim", action="store_true", help="skip the simulator replays")
    args = parser.parse_args()
    check_vendored()
    with tempfile.TemporaryDirectory(prefix="snowline-tests-") as tmp:
        build = Path(tmp)
        run_unit_tests(build)
        if not args.no_sim:
            run_replays(build)
    print("all checks passed")


if __name__ == "__main__":
    main()
