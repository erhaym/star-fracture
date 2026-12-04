# Dogfight pilots

From Stellar's welcome screen, choose **Play → Dogfight (Beta)**. The first five seconds after joining or respawning are free of enemy spawns. After that, white jets with orange accents spawn ahead and to either side, with a successful spawn roughly every 2–3.5 seconds while a slot is free. Up to four enemy jets can be active at once. Pilots close in on stationary players and weave on the way in. Fighters more than 1,800 units away are removed from the encounter.

## How a pilot attacks

1. **Intercept.** The pilot uses your recent movement to estimate where its shot could meet you. It steers toward that point at up to 2.35 radians per second during ordinary pursuit and adjusts speed to close the gap with a cap based on your current speed and a minimum pursuit speed so they can close on a stopped ship. The jet banks visually as it turns.
2. **Fire.** The pilot fires when you're within about 560 units at cruising speed or roughly 185 when you stop, its nose is within about 10° of the predicted firing direction, and the shot path passes a celestial-body obstruction check. Each pilot waits about 0.55–0.95 seconds between shots. Predictions assume your velocity stays constant, so a change of course can spoil the shot.
3. **Break away.** The pilot usually closes to about 52 units before veering aside and holding fire. If your paths would cross too closely, it can break earlier, brake harder, and turn faster. After the break, it resumes pursuit.

Pilots look ahead along their current and intended headings. If either route looks blocked, they check a few alternate directions and prefer the clear one closest to their intended course. Avoiding the player takes priority over avoiding terrain during an emergency turn. Pilots can still crash if they spot an obstacle too late to turn.

## What happens on impact

- An enemy shot that hits you causes a brief red flash and cockpit rattle. The hit is nonlethal.
- One player missile destroys an enemy jet and adds one to the **KILLS** counter.
- Ramming destroys both jets. An enemy that hits a celestial object or the hangar also explodes.

The pilot update, shot prediction, and collision handling are in [combat.c](../src/stellar_modules/combat.c). Run `make test` to check shot prediction, breakaway behavior, and collision handling.
