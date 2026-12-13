# Snowline

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![ESP-Mosaico](https://img.shields.io/badge/ESP--Mosaico-Idea-blueviolet)](https://mosaico.ai)
[![Raylib Lite](https://img.shields.io/badge/Raylib_Lite-0.1.1-blue)](https://components.espressif.com/components/espressif2022/raylib-lite-engine)
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-6.2-red)](https://github.com/espressif/esp-idf)
[![Language: C](https://img.shields.io/badge/Language-C11-brightgreen)](#project-structure)

<p align="center">
  <img src="docs/snowline.gif" alt="Snowline gameplay: the skier weaves between pine trees and passes a red and blue gate" width="360">
</p>

**A downhill slalom game for the ESP-Mosaico.** The slope scrolls up the 480×480 touch screen while you steer a skier between pairs of flags, around the pines and past other skiers and dogs. Drag with a finger or tilt the board, score 10 for every gate, and the slope gets faster after each one. Hit a tree and the skis fly off. Every so often an avalanche chases you down the slope.

Everything is drawn with vector primitives at runtime, so the game ships no texture or font assets. Rules and drawing are plain C shared by the device firmware and the Host simulator.

---

## Quick Start

### Requirements

- An [ESP-Mosaico](https://mosaico.ai) board with Vibe Mode installed.
- The esp-mosaico-vibe workspace with its utils and BSP submodules and ESP-IDF at the workspace's pinned commit. The project's CMake and quality hooks reference the workspace by relative path, so it has to live at `projects/snowline`.
- A host C compiler and Pillow for the simulator.

### Install

From the workspace root:

```bash
git clone https://github.com/proyecto26/snowline-idea.git projects/snowline

# Play it in the browser simulator
python mosaico.py game sim --project projects/snowline

# Build the System Update bundle and install it on the board
python mosaico.py game build --project projects/snowline --target iris
cd projects/snowline
python ../../mosaico.py iris system-update --bundle <path printed by the build>
```

On a blank or unverified board run `python mosaico.py recover` first.

---

## How to Play

| Action | Control |
|:-------|:--------|
| Start a run | Tap **TAP TO SKI** |
| Steer | Drag a finger left or right, or tilt the board |
| Jump | **JUMP** button at the bottom right (one finger can steer while another jumps), joystick **A**, or Space in the simulator |
| Spin a 360 | **JUMP** again while flying off a ramp (the button reads **SPIN**) |
| Escape an avalanche wave | **JUMP** while the button flashes **JUMP!** |
| Turn tilt on or off | **TILT** button on the title screen or in the pause menu |
| Use a joystick | **PAD** button on the title screen or in the pause menu, then **A** on the joystick |
| Pick the joystick channel | **CH** button next to **PAD**: each tap goes 1, 6, 11, then back to 1 |
| Play with two joysticks | P1 steers, P2 jumps: see [Playing with two joysticks](#playing-with-two-joysticks) |
| Pause | Pause button at the top right |
| Resume | **RESUME**, which also re-levels tilt to how you hold the board |

The angle you hold the board at when a run starts counts as level, and about 20° of tilt reaches full speed. A finger on the screen always overrides tilt.

### Virtual Joystick

Run the [Virtual Joystick](https://github.com/proyecto26/virtual-joystick-idea) Idea on a second ESP-Mosaico and turn **PAD** on. Press **A** on the joystick while the title, pause or game over card is up to join; that press only joins. The cards show each joystick's place and the **P1** chip in the HUD turns green while it is connected. The stick steers, **A** starts a run, resumes or jumps, and **START** pauses or resumes. A finger wins over the joystick, and the joystick wins over tilt once its stick has moved, so pressing only buttons leaves tilt steering. The radio only starts when PAD is first turned on. A joystick that reboots gets its place back within 10 s, and holding **SELECT** for 1 s on a card leaves.

Set the joystick and the game to the same channel with **CH** on each of them. It starts on 1 and is kept until the board restarts. Different tables use different channels (1, 6 or 11) to avoid hearing each other's joysticks; players of one game share a channel. With PAD on, the title card shows the channel in use under the buttons, for example **PAD CH 6**. Changing it doesn't free a place: a joystick left on the old channel goes silent and gets its place back if it moves to the new channel within 10 s.

A second joystick can join as P2: see [Playing with two joysticks](#playing-with-two-joysticks).

### Playing with two joysticks

Two people with a Virtual Joystick each can ski one run in tandem: P1 steers and P2 jumps.

1. Turn **PAD** on from the title screen. The card shows both places, **P1 open** and **P2 open**, and the next step: "P1: press A on a joystick to join".
2. Press **A** on the first joystick. It becomes P1 and the card confirms it ("P1 joined: you steer!"). Until P2 joins, P1 also jumps, exactly as with one joystick.
3. The card now says "P2: press A to jump". Press **A** on the second joystick: it becomes P2 and the card confirms it.
4. Press **A** on either joystick (or tap the card) to start. A press that joins, starts or resumes is used for that only, so it never also jumps.
5. During the run P1's stick steers and P2's **A** jumps, spins off a ramp and leaps off the avalanche wave. A **P2** tag sits on the JUMP button. **START** on either joystick, or the pause button, pauses and resumes; **A** on either joystick also resumes. Touch and tilt keep working for whoever holds the board: a finger wins over the stick, and a joystick that only presses buttons never takes steering from tilt.
6. The **P1** and **P2** chips in the HUD are green while connected, blink while a joystick is reconnecting and are faint when the place is open. If P2 is gone for more than 1 s, P1's **A** jumps until P2 is back; if P1 is gone, P2's stick steers until P1 is back.
7. A joystick that reboots keeps its place for 10 s, even mid-run, and the cards say so. After that its place is freed the next time a card is up.
8. To leave, hold **SELECT** for 1 s while the title, pause or game over card is up. If P1 leaves, P2 becomes P1.
9. Joining only works while a card is up, and a third joystick is ignored while both places are taken.

All presses of one tick (touch, Space, both joysticks) are handled together: pause toggles once however many START presses arrive, and a touch JUMP plus an **A** in the same tick are one jump.

### Rules

- Pass between the red and the blue flag of a gate for 10 points.
- The slope starts at 160 px/s. A gate appears after every 20 objects, and the slope speeds up by 3 px/s after each one, up to 300 px/s.
- Trees end the run, unless you jump over them: a pine passing under the skier gives +5, a snow shower and a 2 s speed boost. Landing on a pine is a crash.
- Other skiers go down slower than you, weaving from side to side. Hitting one is a crash; jumping over one gives +5.
- Dogs run straight across the slope. Running into one makes you stumble: half speed and a wobble for 0.8 s. Jumping over one gives +10.
- Riding over the lip of a ramp launches a big jump: 1.2 s in the air, high enough to clear anything under you. Tap **JUMP** in the air to spin a 360 in 0.6 s. A spin finished before landing scores +25; landing mid-spin is a crash.
- After 40 s of play an avalanche starts, announced by a 2 s banner. Its front rolls down from the top at 10 px/s, 3 px/s faster for each later avalanche, and the speed boost from a pine pushes it back at 30 px/s. Survive 20 s for +25 and the front rolls away; if it reaches the skier you are buried and the run ends. The next one starts 35 s after you outrun the last, 3 s sooner each time, never sooner than 20 s.
- The first crash during an avalanche is not the end: the skier tumbles for 1 s, then rides the wave while **JUMP!** flashes for 1 s. Jump in time to get off it with the front a little further back. Miss it and you are buried. This rescue works once per avalanche.
- The best score is kept until the board restarts.

---

## Tests

```bash
# Everything below in one go (from the workspace root): vendored receiver hashes, unit tests, replays
python3 projects/snowline/tests/run_tests.py
```

Or one at a time:

```bash
cd projects/snowline
# The vendored receiver still matches the Virtual Joystick release
shasum -a 256 -c components/pad_rx/pad_rx.sha256
# Rules: gate scoring with an autopilot, crash flow, tilt, pause, CH, joystick, jumps, ramps, spins,
# other skiers and dogs
mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
   tests/model_test.c components/app_game/app_game.c -lm -o build-test/model_test && build-test/model_test
# Avalanche chase and surf rescue: timing, precedence, rescue and pause (white-box, builds the rules in)
cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
   tests/avalanche_test.c -lm -o build-test/avalanche_test && build-test/avalanche_test
# Two joysticks in tandem: roles, P1 or P2 dropping out, presses from several sources in one tick
cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
   tests/tandem_test.c components/app_game/app_game.c -lm -o build-test/tandem_test && build-test/tandem_test
# Joystick path into the game: the vendored receiver core with several joysticks, mapped to model input
cc -std=c11 -Wall -Wextra -Werror tests/pad_input_test.c components/pad_rx/pad_rx_core.c \
   components/app_pad/pad_packet.c components/app_game_runtime/pad_input.c components/app_game/app_game.c \
   -lm -o build-test/pad_input_test && build-test/pad_input_test
# Joystick packet decoder
cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_pad/include \
   tests/pad_packet_test.c components/app_pad/pad_packet.c -o build-test/pad_packet_test && build-test/pad_packet_test

# Recorded replays in the Host simulator (from the workspace root)
python mosaico.py game sim --project projects/snowline --headless --frames 2400 \
    --scenario projects/snowline/tests/weave_and_crash.json
python mosaico.py game sim --project projects/snowline --headless --frames 240 \
    --scenario projects/snowline/tests/tilt_and_pause.json
python mosaico.py game sim --project projects/snowline --headless --frames 100 \
    --scenario projects/snowline/tests/channel_button.json
python mosaico.py game sim --project projects/snowline --headless --frames 240 \
    --scenario projects/snowline/tests/steer_and_jump.json
python mosaico.py game sim --project projects/snowline --headless --frames 600 \
    --scenario projects/snowline/tests/ramp_and_spin.json
python mosaico.py game sim --project projects/snowline --headless --frames 900 \
    --scenario projects/snowline/tests/skiers_and_dogs.json
python mosaico.py game sim --project projects/snowline --headless --frames 2000 \
    --scenario projects/snowline/tests/avalanche_outrun.json
python mosaico.py game sim --project projects/snowline --headless --frames 2000 \
    --scenario projects/snowline/tests/avalanche_rescue.json
python mosaico.py game sim --project projects/snowline --headless --frames 1800 \
    --scenario projects/snowline/tests/avalanche_buried.json
# Joystick replays: the packet script feeds the Host receiver stand-in
PAD_RX_SCRIPT=projects/snowline/tests/pad_rx_scripts/solo.txt \
python mosaico.py game sim --project projects/snowline --headless --frames 95 \
    --scenario projects/snowline/tests/joystick_solo.json
# Two joysticks join (a third is ignored), P2 jumps, P2 reboots and rejoins, P2 pauses
PAD_RX_SCRIPT=projects/snowline/tests/pad_rx_scripts/two_players.txt \
python mosaico.py game sim --project projects/snowline --headless --frames 290 \
    --scenario projects/snowline/tests/two_joysticks.json
# P1 drops out: after 1 s P2's stick steers, until P1 is back
PAD_RX_SCRIPT=projects/snowline/tests/pad_rx_scripts/p1_drop.txt \
python mosaico.py game sim --project projects/snowline --headless --frames 165 \
    --scenario projects/snowline/tests/two_joysticks.json
```

`run_tests.py` also checks the end state of every replay (phase, score, state hash and so on).
A packet script's `player` column is checked as it plays, and a mismatch stops the simulator.
The format is in [components/pad_rx/README.md](components/pad_rx/README.md#packet-script).

The RNG uses a fixed seed, so the same inputs always produce the same run.

### Vendored joystick receiver

`components/pad_rx/` and `components/app_pad/` are copied unchanged from the [Virtual Joystick](https://github.com/proyecto26/virtual-joystick-idea) repository at commit [`f66750a`](https://github.com/proyecto26/virtual-joystick-idea/commit/f66750a), the first with the channel setting (`pad_rx_set_channel`). It moves to tag `v0.3.0` once that release is tagged. `pad_rx.sha256` lists the copied files, and `shasum -a 256 -c components/pad_rx/pad_rx.sha256` (also run by `tests/run_tests.py`) fails if any of them is edited here. To update, follow [components/pad_rx/README.md](components/pad_rx/README.md#vendoring).

---

## Project Structure

```
snowline/
├── components/
│   ├── app_game/                  # Rules: pure C, no Engine or display dependency
│   │   ├── include/app_game.h     # Public API and read-only world view
│   │   └── app_game.c
│   ├── app_game_runtime/          # Engine adapter: input, IMU, joystick, state JSON
│   │   ├── app_game_runtime.c
│   │   ├── pad_input.c            # Receiver slots to model input
│   │   └── game_view.c            # Vector drawing of the slope, skier and menus
│   ├── pad_rx/                    # Vendored: Virtual Joystick receiver, two slots, Host stand-in
│   └── app_pad/                   # Vendored: the joystick packet decoder pad_rx uses
├── main/game_entry.c              # Selects the game module for the Engine
├── tests/
│   ├── model_test.c               # Host unit tests for the rules
│   ├── avalanche_test.c           # White-box tests for the avalanche chase
│   ├── tandem_test.c              # Two joysticks: roles, dropouts, presses in one tick
│   ├── pad_input_test.c           # Vendored receiver core plus pad_input.c, several joysticks
│   ├── pad_packet_test.c          # Joystick packet decoder
│   ├── run_tests.py               # All of the above plus the replays and their end states
│   ├── pad_rx_scripts/            # Joystick packet scripts for the replays
│   ├── joystick_solo.json         # One joystick joins, starts, steers, jumps and pauses
│   ├── two_joysticks.json         # Turns PAD on; the packet scripts do the rest
│   ├── channel_button.json        # CH cycles on the title card and in the pause menu
│   ├── weave_and_crash.json       # Simulator replay
│   ├── steer_and_jump.json        # Two-finger replay: steer and JUMP
│   ├── ramp_and_spin.json         # Ride a ramp and land a 360
│   ├── skiers_and_dogs.json       # Trip over a dog, weave past other skiers
│   ├── avalanche_outrun.json      # Jump pines to outrun the first avalanche
│   ├── avalanche_rescue.json      # Crash in the chase, jump off the wave, outrun it
│   ├── avalanche_buried.json      # Ignore the avalanche and get buried
│   └── tilt_and_pause.json        # Simulator replay
├── docs/snowline.gif
├── game.sim.json                  # Sources shared by the Host simulator and firmware
├── LICENSE
└── README.md
```

---

## 💜 Sponsors

This project is free and open source. Sponsors help keep it maintained and growing.

[**Become a Sponsor**](https://github.com/sponsors/proyecto26) | [Sponsorship Program](https://proyecto26.com/sponsors/)

## 🤝 Contribution

When contributing to this repository, please first discuss the change you wish to make via issue,
email, or any other method with the owners of this repository before making a change.

Contributions are what make the open-source community such an amazing place to learn, inspire, and create. Any contributions you make are **greatly appreciated** ❤️.

You can learn more about how you can contribute to this project in the [contribution guide](https://github.com/proyecto26/.github/blob/master/CONTRIBUTING.md).

## ⚖️ License

This repository is available under the [MIT License](./LICENSE). Files generated from the ESP-Mosaico game template keep their `SPDX-License-Identifier: Apache-2.0` headers.

## Happy vibe coding 💯

Made with ❤️ by [Proyecto 26](https://proyecto26.com) - Changing the world with small contributions.

One hand can accomplish great things, but many can take you into space and beyond! 🌌

Together we do more, together we are more ❤️ <img width="150px" src="https://avatars0.githubusercontent.com/u/28855608?s=200&v=4" align="right">
