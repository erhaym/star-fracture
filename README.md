# Star Fracture

Fly a spacefaring F-16 through a procedurally generated universe. Skim cloud-covered worlds, explore drifting wrecks, and listen to a cockpit radio with very little of value to say.

Star Fracture is written in C. Its software renderer draws the 3D scene, and SDL2 handles the window, input, and audio.

Vibe-coded using GPT-6.2-Sol.

## Build and run

You need a C11 compiler, Make, pkg-config, and the SDL2 development libraries.

```sh
make
./star-fracture
```

Keep `radio.wav` alongside the executable to hear the cockpit radio.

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
SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./star-fracture --smoke-test
```

## Preview

![Star Fracture gameplay preview](preview.png)
