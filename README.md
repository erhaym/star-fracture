# Star Fracture

![Star Fracture gameplay preview](assets/preview.png)

Star Fracture is written in C. Its software renderer draws the 3D scene, and SDL2 handles the window, input, and audio.

Vibe-coded using GPT-6.2-Sol.

## Versions

- **Star Fracture** is the original spaceflight sandbox, with procedural planets, derelict ships, and enemy encounters.
- **Stellar** adds a two-way black hole with a 3D transit sequence. On the other side, a red sky holds more galaxies, unusual planets, and UFOs. [Stellar guide](docs/stellar.md)

## Build and run

You need a C11 compiler, Make, pkg-config, and the SDL2 development libraries.

```sh
make
./build/star-fracture
```

The build puts both games and the cockpit radio asset in `build/`. To build just Star Fracture, use `make star-fracture`. For the portal variant, see [Stellar](docs/stellar.md).

Game sources are in `src/`, and shared assets are in `assets/`.

## Controls

| Input | Action |
| --- | --- |
| WASD | Pitch and steer |
| Up / Down | Forward / reverse thrust |
| Shift | Boost |
| Space | Brake |
| Mouse | Orbit the camera |
| C / Tab | Center the camera / toggle cursor capture |
| Left click / Right click | Fire missiles / reload |
| F | Toggle the radio |
| R / Esc | Restart / quit |

## Headless test

```sh
make test
```
