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
| Use a joystick | **PAD** button on the title screen or in the pause menu |
| Pause | Pause button at the top right |
| Resume | **RESUME**, which also re-levels tilt to how you hold the board |

The angle you hold the board at when a run starts counts as level, and about 20° of tilt reaches full speed. A finger on the screen always overrides tilt.

### Virtual Joystick

Run the [Virtual Joystick](https://github.com/proyecto26/virtual-joystick-idea) Idea on a second ESP-Mosaico and turn **PAD** on. The title screen shows the link status and a dot next to the pause button turns green while a joystick is connected. The stick steers, **A** starts a run or resumes, and **START** pauses or resumes. A finger wins over the joystick, and the joystick wins over tilt. The radio only starts when PAD is first turned on.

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
# Rules: gate scoring with an autopilot, crash flow, tilt, pause, joystick, jumps, ramps, spins,
# other skiers and dogs
cd projects/snowline
mkdir -p build-test && cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
   tests/model_test.c components/app_game/app_game.c -lm -o build-test/model_test && build-test/model_test
# Avalanche chase and surf rescue: timing, precedence, rescue and pause (white-box, builds the rules in)
cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_game/include \
   tests/avalanche_test.c -lm -o build-test/avalanche_test && build-test/avalanche_test
# Joystick receiver state machine
cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_pad_rx/include -Icomponents/app_pad_rx \
   tests/pad_rx_test.c components/app_pad_rx/pad_rx_core.c components/app_pad_rx/pad_packet.c \
   -o build-test/pad_rx_test && build-test/pad_rx_test
# Joystick packet decoder
cc -std=c11 -Wall -Wextra -Werror -Icomponents/app_pad_rx/include \
   tests/pad_packet_test.c components/app_pad_rx/pad_packet.c -o build-test/pad_packet_test && build-test/pad_packet_test

# Recorded replays in the Host simulator (from the workspace root)
python mosaico.py game sim --project projects/snowline --headless --frames 2400 \
    --scenario projects/snowline/tests/weave_and_crash.json
python mosaico.py game sim --project projects/snowline --headless --frames 240 \
    --scenario projects/snowline/tests/tilt_and_pause.json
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
```

The RNG uses a fixed seed, so the same inputs always produce the same run.

---

## Project Structure

```
snowline/
├── components/
│   ├── app_game/                  # Rules: pure C, no Engine or display dependency
│   │   ├── include/app_game.h     # Public API and read-only world view
│   │   └── app_game.c
│   ├── app_game_runtime/          # Engine adapter: input, IMU, joystick, state JSON
│       ├── app_game_runtime.c
│   │   └── game_view.c            # Vector drawing of the slope, skier and menus
│   └── app_pad_rx/                # Virtual Joystick receiver (ESP-NOW) and Host stand-in
├── main/game_entry.c              # Selects the game module for the Engine
├── tests/
│   ├── model_test.c               # Host unit tests for the rules
│   ├── avalanche_test.c           # White-box tests for the avalanche chase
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
