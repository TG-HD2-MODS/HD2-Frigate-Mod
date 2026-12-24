# Warp Bubble Test: Charon frigate

Ship model: Project Charon: Heavy Frigate by Kado3D

It replaces the public Warp Bubble Test (same mod id): use one or the other.

## Install and test

1. Double-click `Compile-Shaders.bat` once. It makes the five `.dxbc` files in `shaders\`. Every line should say OK.
2. Copy this folder into `HellForge\mods`, removing `warp-bubble-test` (and `frigate-jump-test`).
3. Solo mission, call "Warp Bubble Test" (Up Up Down Left Right Down Up) or Resupply, look up 70 m above the beacon.
   The frigate teleports in with the wobble, holds 45 s, then wobbles as it shrinks away and teleports out.
4. Anti-air: on an Automaton mission with gunships or dropships about (or Illuminate, for Stingrays and Watchers), its two
   deck turrets fire Rocket Sentry rockets at the nearest flyer within 450 m while it holds.

Log: `logs\sessions\<session>\game\mod-sfs.warp-bubble-test.log`. HellForge's logs show your time zone, and some of its session files show your Windows user name in folder paths. Take both out before you post them in public.

## What was changed on the model (`tools/make_charon.py`)

- The top and bottom of the bow are pressed into flat plates, the very tip a little less (`TOP_CAP`, `BOTTOM_CAP`,
  `TIP_KEEP` in the script).
- Its cannons, the two long barrels along the top of the bow, hang under the front on a gun mount.
- Two Rocket Sentry style anti-air turrets stand out on the bow's wing plates, one each side, so each can lean down
  over its own side.
- Helldivers colours: each texel of the model's panel sheet is put in a zone (dark grey hull, near-black trim, lighter
  steel, Super Earth yellow), coloured by the lookup texture rows in `hellforge-data.json`. The blue lights are yellow.
- The flames and the starfield are gone. Each of the four engines glows from inside instead, no plume: a disc set into
  its end cap, just behind the cap's surface, white-hot in the middle, bright blue at the rim, with vanes and rings across it
  (`shaders/warp_engine_glow.hlsl`, `models/engine_glow.obj`).
- The weapons are jointed so they can turn and tilt: each turret and each cannon sits on a yaw joint (turns) with a
  pitch joint under it (tilts): `turret_l_yaw`/`turret_l_pitch`, `turret_r_...`, `cannon_l_...`, `cannon_r_...`.
  The turrets already use them: they turn and tilt onto the nearest flyer, fire once they are on it, and turn back to
  face forward when there is none. The cannons don't fire yet; while the frigate holds they sweep slowly to show the
  joints work (`CANNON_TEST` in `src/warp_bubble_test.c`, set it to 0 to keep them still).
- Turret targets, and only these (`FLYERS` in `src/warp_bubble_test.c`): Automaton Dropships and Gunships, Shriekers,
  Dragonroaches, Leviathans, Illuminate Dropships and Stingrays, found by their spawns and, for dropships, in the game's
  squad transports.
- The rockets are guided by the mod itself, each onto the flyer its turret fired at and nothing else (HellForge's
  homing rule took any enemy near the rocket's path, ground enemies too). The mod finds each of its rockets in the
  game's projectile pool and turns it towards its flyer every update.
- Flyers below the ship: a turret fires the nearest way it can see past the hull (out over the side, tilted down as
  far as is clear), and the rocket curves down and in. It flies straight while over the deck, and if the hull is
  between it and its flyer it first goes out past the hull's side and below the keel. It never turns into the hull:
  every update it checks that its next 0.2 s are clear of it.
- Launches never go through the ship: `tools/make_charon.py` casts rays from both racks against the hull for every 5
  degrees of turn and writes the lowest clear tilt to `src/turret_arcs.h`, with the hull as 1 m columns for the guidance.
- In the log, `a rocket is in the pool's slot` (first 3 rockets) means the guidance found its rockets. `under the
  hull's edge: it curves down` marks a shot at a flyer below the ship.
- The log lists each new kind of thing spawned in a mission and, every 5 s while the frigate holds, how many flyers are
  tracked and located and how far the nearest is.
- The warp bubble, its ring and light column are 0.7 of their first size (the bubble 91 m across).
- Scaled to about 81 m long. The model's own normal map, panel detail and roughness are kept in `textures/frigate_data.png`.

To rebuild after changing the script: `python tools/make_charon.py <path to Project_Charon_Heavy_Frigate.glb>`. The
turrets' joints, racks, arcs and the hull grid go into `src/turret_arcs.h` by themselves; if it prints different
cannon joint positions, copy them into `g_cannons` in `src/warp_bubble_test.c`.