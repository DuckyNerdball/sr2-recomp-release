# Starkiller in Saints Row 2: working notes

Everything found and built so far, in one place. Plans live in `STARKILLER_PLAN.md` (phases) and
`STARKILLER_MVP.md` (the current order, which overrides the plan). Last updated 2026-12-05 22:00.

## How to play it

| Control (on foot) | Does |
|---|---|
| hold LB, tap X | Force Push: throws every vehicle in a 35 degree cone in front of you (25 m) |
| hold LB, tap A | Force Dash: 6 m forward in 0.15 s, stops at walls |
| LB alone | reaches the game on release (quick throw / human shield happen on release, not press) |
| F2 or L3+R3 | dev menu; the **Powers** tab has every setting below |

In a vehicle the pad is untouched. A small box bottom left lists the controls while on foot.
Sword combat: Weapons tab, `samurai_sword` or `dual_swords` (SR2's own melee).

## Switches (environment variables; each feature also has a Powers tab row)

| Variable | Effect |
|---|---|
| `SR2_POWERS=0` | Force Push off |
| `SR2_PUSH_CHORD=0` | LB chord off (pad untouched) |
| `SR2_PUSH_WAKE=0` | do not wake sleeping (parked) cars first; they will not move |
| `SR2_DASH=0` | Force Dash off |
| `SR2_POWER_ANIMS=0` | no animations with the powers |
| `SR2_CONTROLS_HINT=0` | controls box hidden |
| `SR2_STATUE=0` | statue test box off |
| `SR2_LUA=0` | Lua console off |
| `SR2_TEST_PAD=1` | allows `@pad` button/stick injection (test runs only) |

## Console (`run\lua_in.txt` -> `logs\lua_out.txt`, game thread, `=expr` returns a value)

Lua runs in the game's own state (`teleport("#PLAYER#", "apartments_$nav-warp")`,
`set_time_of_day(23, 0)`, `action_play_do("#PLAYER#", "<anim_actions name>", nil, true)`).
Native commands:

| Command | Does |
|---|---|
| `@push`, `@pushlast`, `@pushasleep` | fire a push; push only the last spawned car; push it once its island sleeps |
| `@veh <id or name>` | spawn a vehicle as the dev menu does |
| `@set <strength/lift/range/cone/spin> <v>` | push parameters |
| `@wake 0/1` | wake sleeping bodies before pushing |
| `@dash [m] [ms]` | one dash |
| `@warp x y z` | character warp (the teleport native's call) |
| `@anim push/dash/dashend [name or -]` | animations played with the powers |
| `@pad <hex> <ms> [lx ly [rx ry]]` | inject buttons / sticks (needs `SR2_TEST_PAD=1`) |
| `@mem <hex addr> [words] [*]` | dump guest memory as hex + float (`*` follows the pointer first) |
| `@cam [copy 0-2] [v/h/4]` | statue camera copy and FOV interpretation (research) |
| `@statue on/off`, `@statue mode 0/1/2`, `@statue offset x y z` | statue box: in frame / overlay / both; move it for tests |
| `@probe`, `@dumpdeep <tag>` | rigid bodies near the player; player + pointees to `logs\deep_<tag>.bin` |

## Unattended test harness

`Run-SR2.ps1 -NoBuild -Secs N [-Scale 1]` with `SR2_AUTOCONTINUE=1 SR2_TEST_PAD=1` loads the save and
plays. A feeder script in the session scratchpad writes chunks into `run\lua_in.txt` one at a time
(chunks separated by `----`, `#sleep N`, `#burst <name> <count> <ms>` takes PrintWindow screenshots).
The chord needs LB held first: `@pad 0100 2500`, then `@pad 4100 200` (push) or `@pad 1100 200` (dash).
Test spot: `apartments_$nav-warp`, player at about (756.1, -4.0, 461.4); a wall at x = 737.2 walking -x;
open road toward -z.

## Game facts (disc xex, no title update)

**Player** `*(0x835B8C18)`: +0x14 position (feet), +0x20 / +0x2C / +0x38 right / up / forward (y up,
left-handed), +0x4C object type (1 = human), +0x568 character controller (vtable 82084974).
Controller +0x8 = Havok 5.5 hkpCharacterProxy (vtable 82084810): +0x10 velocity, +0x40 shape phantom
(position at phantom +0xD0), +0x130 stepInfo (dt at +8), +0x140 gravity. Proxy +0x30 is NOT the
position (reads 0).

**Character integrate** `sub_8243F948(proxy r3, collector r4, ..., stepInfo r7, ..., gravity r9)`;
the caller puts the frame's velocity in proxy +0x10 just before. `sub_829EADE0` is
applySurfaceInteractions, not integrate.

**Havok**: 5.5.0-r1. `hkpEntity::activate` = `sub_82A02510` (entity +0xB8 island, +0xD0 motion).
hkpRigidBody vtable 8208429C. The player has no rigid body.

**Camera** `0x82B7A258` (written by the camera_look_through native `0x82724A58` through
`sub_821A7700`): +0x2C position, +0x50 3x3 rows right / up / forward, +0xBC FOV in degrees (58 on
foot); three copies each (strides 0x0C, 0x24, 4). The FOV is horizontal **at 4:3**: vertical
tan = tan(fov/2) x 0.75, horizontal = vertical x window aspect.

**Lua natives** (681, from emulating the registration function `0x8274D870`): teleport `0x82745008`,
character warp `sub_8268BB60(char, &pos, &orient3x3, 0, 1, 0, 0, 0)`, action_play_do `0x8273DF28`
(returns 1 / 0), set_time_of_day `0x82743258`, character_ragdoll `0x827390C8`, inv_item_equip
`0x82730970`, effect_play_for_object `0x8273EDB8`, audio_play_for_character_do `0x82723838`.
ug_lib.lua: `action_play_do(name, anim, morph, force_play, stand_still)`.

**Lua state** pointer and the console's safe-call rules are in `src\sr2_lua.cpp` (no GC during a chunk,
only when no Lua call is in progress). setjmp `0x82A8D140`, longjmp `0x82A8CE20`.

**Main render pass** (SR2_TRACE=1, one frame): surface 0F0003C0 (pitch 960, 1X), depth 000101E0
(D24FS8), 960x640 guest viewport, ZSCALE -1 / ZOFFSET 1 (reversed depth), opaque zfunc 6 = GEQUAL.
Vertex constants c4..c7 = world-view-projection rows; z row = w row - 0.15 (near 0.15 m, no far
plane); projection x 1.352, y 2.376 on foot. Order: opaque (z write) -> depth copy (RB_COPY_CONTROL
source 4) -> transparents (no z write) -> color resolve. `SR2_TRACE_SECS=n` picks the traced frame.

**In-frame drawing** (SDK): `include/rex/graphics/host_overlay.h` (app sets mesh + world matrix +
camera via `command_processor()->host_overlay()`), `src/graphics/d3d12/host_overlay_d3d12.cpp`
(finds the main pass and the frame's view-projection, draws before the main pass's depth copy).
Console: `@statue on|off`, `@statue mode 0|1|2` (in frame / ImGui overlay / both),
`@statue offset x y z` (player axes, test aid). `SR2_STATUE_MODE`.

## What was tried (WRONG = do not try again)

Dash:
- Writing the player position, holding the speed field, writing controller +0x150: 0 m (overwritten
  every frame). WRONG.
- Calling `sub_829EADE0`: nothing (wrong function). WRONG.
- Override `sub_8243F4B0` writing +0x150: applied, 0 m. WRONG.
- Teleport steps: 6 m but 2 m through a wall. WRONG, not shipped.
- Writing floats through r4 of the integrate: access violation (it is a collector). WRONG.
- Measuring distance from proxy +0x30: reads 0, dashes ran their whole budget (8-11 m). WRONG.
- **Works:** override `sub_8243F948`, write velocity into proxy +0x10 for our proxy only, measured from
  the phantom position, until 6 m or the time budget. 9 of 10 open-ground dashes 5.97-6.00 m; into a
  wall from 4 m: 4.00 m, stopped.

Push:
- Parked cars ignore written velocity (island asleep). Wake with `hkpEntity::activate` first: 20-23 m.

Animations (on an unarmed, standing player):
- "melee grab throw forward": a two-handed shove, used for Push.
- "dive": plays, but ends lying on the ground; Dash animation is off by default.
- "throw item", "tackle", "jump sprint start", "move attack a": nothing visible.
- Playing "land run" / "jump land" right after "dive" to cut it short: not started (returned 0).

Camera FOV:
- 58 read as vertical: box 20 % small. WRONG.
- 58 read as horizontal at 16:9: box far too big. WRONG.
- Horizontal at 4:3: matches the player's silhouette at 1x1 and 2x2.

## Gates

| Gate | State |
|---|---|
| Phase 0 (console) | passed, `faad232` |
| Phase 1 vehicle push | Hayden: "push works", `a8c62d0` |
| B1 dash | passed in game by Hayden, `7d47487` |
| B2 box glued to the player | passed unattended (orbit + walk, 1x1 and 2x2, `logs\gate_B2_*.png`); Hayden's look pending |
| B3 box hidden by walls / cars | passed unattended (car in front hides the box, 1x1 and 2x2, `logs\gate_B3_*.png`); Hayden's look pending. SDK changes not committed yet |
| Hide SR2 player model | after B3 |
| Load Static (`E:\Projects\Codex\starkiller\starkiller.obj`) | after that: 30 rigid parts, SR2 rig space, metres, +Y up, +Z forward, `map_Kd` colour + `map_Ke` glow mask (add glow after lighting, pulse when a power fires). Lighter mannequin in `mannequin\` for the first load test |

## The model contract (made by the TFU session)

- Folder `E:\Projects\Codex\starkiller\`, never committed. Read its `README.txt` first.
- TFU-side notes: `E:\Projects\ForceUnleashed\tfu-recomp\docs\STATUS.md` (commit 995ae72).
- SR2 rig: `sr2_main_rig.rig_xbox2` in `preload_anim.vpp_xbox2`. 51 skinning bones; 36-byte records
  from 0x240 (inverse-bind translation 3 floats, position relative to parent 3 floats, parent i32, -1,
  name offset); all bind rotations identity; names sequential from 0x197C.

## Not now

- Pedestrian push, Repulse, Lightning, Grip (cut until the MVP gate).
- Force Unleashed saber / power animations: the plan's pose recorder (Phase 4) in the TFU recomp,
  stored locally only. The model follows SR2's bone palette after the MVP (51 skinning matrices; layout
  to tell the TFU session).
- Nothing from either disc goes in git. ChaosTheory1075/sr-ps5 is GPL-3.0: read only.
