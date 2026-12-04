# Star Fracture

![Stellar gameplay preview](assets/stellar-flight-preview.png)

Star Fracture is written in C. Its software renderer draws the 3D scene, and SDL2 handles the window, input, and audio.

Vibe-coded using GPT-6.2-Sol.

## Versions

- **Stellar** is the default edition. Fly a custom spacefighter, rescue drifting astronauts, and take a two-way black hole to a red dimension filled with unusual planets and UFOs. [Stellar guide](docs/stellar.md)
- **Star Fracture** is the original edition, with procedural planets, derelict ships, enemy encounters, and an F-16.

## Build and run

You need a C11 compiler, Make, pkg-config, and the SDL2 development libraries.

```sh
make
./build/stellar
```

To play the original, run `make star-fracture` and then `./build/star-fracture`. Use `make all` to build both editions.

Game sources are in `src/`, and shared assets are in `assets/`.

## Stellar modes

Choose **Play** to open the mode menu. **Explore** is the original Stellar experience.
In **Dogfight (Beta)**, white jets with orange accents pursue you. Their shots cause a brief red flash and cockpit rattle on impact.
One missile hit takes down an enemy and adds to your kill count. See the [Dogfight pilot guide](docs/dogfight-pilots.md) for pursuit tactics and collision rules.

## Controls

| Input | Action |
| --- | --- |
| Z / S | Pitch up / down in Stellar (AZERTY) |
| W / S | Pitch up / down in the original |
| Q / D | Yaw left / right using RCS in Stellar |
| A / E | Roll left / right in Stellar |
| A / D | Steer left / right in the original |
| Up / Down | Forward / reverse thrust |
| Shift | Boost |
| Space | Brake |
| Mouse | Orbit the camera |
| C / Tab | Center the camera / toggle cursor capture |
| Left click / Right click | Fire missiles / reload |
| F | Toggle the radio |
| R | Restart |
| Esc | Return to welcome screen in Stellar / quit in the original |

## Headless test

```sh
make test
```
