# Star Fracture

![Stellar gameplay preview](assets/stellar-flight-preview.png)

Star Fracture is written in C. Its software renderer draws the 3D scene, and SDL2 handles the window, input, and audio.

Vibe-coded using GPT-6.2-Sol.

Fly a custom spacefighter, rescue drifting astronauts, and take a two-way black hole to a red dimension filled with unusual planets and UFOs. [Stellar guide](docs/stellar.md)

## Build and run

You need a C11 compiler, Make, pkg-config, and the SDL2 development libraries.

```sh
make
./build/stellar
```

The entry point is `src/stellar.c`. Game modules are in `src/stellar_modules/`, and assets are in `assets/`.

## Game modes

Use **Spacejet Skin** to preview and save a preset, or **Resolution** to select a render quality. Choose **Play** to open the mode menu. In **Explore**, you can discover planets and rescue astronauts.
In **Dogfight (Beta)**, white jets with orange accents pursue you. Their shots cause a brief red flash and cockpit rattle on impact.
One missile hit takes down an enemy and adds to your kill count. See the [Dogfight pilot guide](docs/dogfight-pilots.md) for pursuit tactics and collision rules.

## Controls

| Input | Action |
| --- | --- |
| Z / S | Pitch up / down (AZERTY) |
| Q / D | Yaw left / right using RCS |
| A / E | Roll left / right |
| Up / Down | Forward / reverse thrust |
| Shift | Boost |
| Space | Brake |
| Mouse | Orbit the camera |
| Scroll wheel | Move the chase camera closer / farther away |
| C / Tab | Reset the camera view / toggle cursor capture |
| Left click / Right click | Fire missiles / reload |
| M | Toggle game audio |
| R | Restart |
| Esc | Return to the welcome screen |

## Headless test

```sh
make test
```
