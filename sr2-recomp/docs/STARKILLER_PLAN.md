# Starkiller in Saints Row 2: work order (Project Codex, first crossing)

Written 2026-12-05. Source: project docs 57, 60, 62, 65, 66, 67 and the research report of the same day.
This file is the work order for Claude Code sessions run on the PC. Addresses are for the SR2 disc image
(default.xex SHA-1 56cba9189d6ded13a60fe4b9ac4c29b2ab34b0f8). Addresses, offsets and method only.

Marks: **V** verified in game, **U** unverified, **R** claimed by the research report and not checked locally.

## Status

**Phase 0: PASSED and committed (`faad232`, 2026-12-05). Gate seen in game by Hayden at 18:05.**
- setjmp `0x82A8D140`, longjmp `0x82A8CE20`. Three methods agree: Lua 5.0 call chain from lua_pcall;
  body shape (same registers saved/restored, longjmp calls RtlUnwind, setjmp 0x320 after it); TFU1
  `sigmatch.py` single 24-instruction match for each. In the manifest; rebuild shows 0 "Unresolved".
- Console is `src\sr2_lua.cpp` / `sr2_lua.h`, run from the frame timer hook. `run\lua_in.txt` ->
  `logs\lua_out.txt`; a chunk starting with `=` returns a value; `SR2_LUA=0` turns it off.
- Error half of the gate PASSED (run 20261205_173405): 5 syntax + 5 runtime errors returned as text,
  game ran the full 140 s.
- Effect half PASSED 18:05 (Hayden, outdoors): `set_time_of_day(23, 0)` gave evening, `(12, 0)` full
  daylight. Argument order is (hour, minute), from the game's own scripts (bh03.lua `(20, 0)`, bh06.lua
  `(18, 30)`, ss02.lua `(23, 0)`). Read-back: `get_game_time()` returns a table {hours, minutes, seconds,
  day, month, year}; 13:57 -> set (20, 0) -> 20:01. `cellphone_get_time` exists only in the UI Lua state.
- 1,278 Lua globals; `teleport`, `set_time_of_day`, `character_ragdoll` are callable functions. There is
  no `table` library in the game state (strict globals in system_lib.lua reject it).
- Readable check is `sr2guest::Readable` in `src\sr2_guest.h`: page-based, no address-range rule.
- Build guard: `SR2-BuildGuard.ps1`, used by Run/Auto/Bench/Test-RTV, refuses a build tree that is not on
  LLVM clang and the pinned SDK. `CMakeLists.txt` has no machine-specific paths.

**Phase 1 (vehicles), 2026-12-05 18:55: built, rehearsed unattended, waiting for Hayden at the gate. Not committed.**
- `src\sr2_powers.cpp` / `.h`, Powers tab in the dev menu, chord hold LB + tap X on foot.
- Sleeping bodies CONFIRMED and SOLVED. Without a wake, a parked car (island asleep) keeps the written
  velocity and moves 0.00 m over 60 frames (two runs). Havok is 5.5.0-r1; `hkpEntity::activate` is
  `sub_82A02510` (offsets from the image's own hkClassMember tables: entity +0xB8 simulationIsland, +0xD0
  motion). Calling it first: island 0 -> 1, the car moves 20-23 m in 60 frames (two clean runs, and 4
  more asleep cars in the chord runs). Kill switch `SR2_PUSH_WAKE=0`.
- Chord: LB is hidden from the game while held; released without X it reaches the game as a 120 ms tap,
  so quick throw happens on LB release instead of press. In a vehicle the pad is untouched (LB there is
  cruise control / rudder). `SR2_PUSH_CHORD=0` turns it off.
- Unattended rehearsal (run 20261205_184756, pad injected through the same hook): 10/10 chords fired,
  8/10 pushes hit the parked test car, 2 found it outside the 35 degree cone. Every hit moved (7-22 m);
  3 dev-spawned cars were despawned by the game between 10 and 60 frames after flying. No crash.
- Human type is 1 (player +0x4C), ~50 type-1 objects nearby. NPC push not started.
- Console test commands: `@push`, `@pushlast`, `@pushasleep`, `@veh <id|name>`, `@set <param> <v>`,
  `@wake 0|1`, `@pad <hex> <ms>`.

## Decision

1. Powers first (rebuild them with SR2's own physics). Days. This is the first cross-game result.
2. His real model second, by drawing it ourselves inside the SR2 recomp's D3D12 backend, fed by a capture
   taken inside the TFU recomp. Weeks. No SR2 mesh writer, no second game running.
3. Not doing: converting Starkiller into an SR2 character mesh (no public writer handles rigs or morphs,
   360 textures unsolved in public tools), and not doing the two-process pixel compositor.

## Where the work happens

| Work | Where | Why |
|---|---|---|
| Phases 0-2 (SR2 console, powers, kit) | Claude Code in `E:\Projects\SaintsRow` | Needs the generated C++, the decrypted image, builds and run logs. The chat workspace cannot compile |
| Phases 3-4 (capture, pose recorder) | Claude Code in `E:\Projects\ForceUnleashed\tfu-recomp` | Same, on the TFU side |
| Phase 5 (renderer in SR2) | Claude Code in `E:\Projects\SaintsRow` | SDK patch + app code |
| Planning, research, project docs, go/no-go calls | claude.ai project chat | Docs live there |

## Rules for every session

- Read `sr2-recomp\CLAUDE.md` first. Never hand-edit generated code; change the manifest and regenerate.
- One feature per commit. Two crashes on one feature: stop, write it down, move on.
- Every new behaviour gets an env-var or menu kill switch and one log line that says why it did nothing.
- All guest calls and guest memory writes happen on the game thread (frame timer hook `0x829378B8`).
  The ImGui dialog only posts requests.
- Check a guest pointer is readable before dereferencing, with a page-based check and never an
  address-range rule. Live pointers sit both below 0x80000000 (rigid bodies) and above 0xA0000000 (the Lua
  state was at 0xA9BCF740 in one run; a range rule copied from TFU rejected it and the console did nothing).
- Build environment: configure only from a shell with the VS dev environment and LLVM clang first on
  PATH, with `rexglue_DIR` pointed explicitly at the pinned fork. A configure without that picked up
  llvm-mingw clang and BioShock's SDK through CMake's user package registry. The guard belongs in the
  build scripts (fail if the compiler or SDK path is not the expected one), not as local paths in
  `CMakeLists.txt`.
- Test with `Run-SR2.ps1` / the `Auto-SR2.ps1` queue and `SR2_AUTOCONTINUE=1`. A feature is not done until
  Hayden has seen it in game; "no crash" is not "works".
- Do not upgrade the SDK. Stay on the pinned fork + `patches\rexglue-sdk.patch`. (R: upstream is at 0.13.0
  and says its API is unstable.)
- Do not download ripped models, uncredited tool bundles, XDK-derived signature packs or symbol dumps.
  Trust native names only if they appear in our own extracted 691-native map.
- Push with `Push-SR2.ps1`. Nothing derived from the disc goes in the repo.

## Known SR2 anchors (all V unless marked)

| What | Where |
|---|---|
| Game-thread hook | `0x829378B8` (frame timer) |
| Local player | `*(0x835B8C18)`; inventory +0x10B4; current vehicle handle +0xD64 |
| Object table | `0x835924A0`, 16-byte slots, index = handle & 0xFFF, object ptr at +0xC; valid if object+0x44 == handle |
| Object | +0x14 position (3 floats), +0x20 orientation 3x3, forward = third row (+0x38), +0x4C type (5 = vehicle) |
| Vehicle physics | +0x84D8 byte = body ready; +0x554 rigid body ptr; body +0x1A0 linear velocity, +0x1B0 angular (4 floats, y up) |
| Vehicle in air | `sub_827B11B8(vehicle)` |
| Lua 5.0 | state ptr `0x83785514` (read it every time, the state lives on the heap); luaL_loadbuffer `0x829CCA40`; lua_pcall `0x829C93B0`; settop `0x829C8100`; gettop `0x829C80E8`; tostring `0x829C8750` |
| setjmp / longjmp | `0x82A8D140` / `0x82A8CE20` (session report, three methods agree) |
| Native registration | `0x8274D870` (691 natives); name map in scratch `natives.json` (regenerate if missing) |
| Pad | `XamInputGetState` override; pad hidden from the game while the menu is open |
| Dev menu | `sr2-recomp\src\sr2_dev.h`, `sr2_hooks.cpp` (`DevMenuGameCalls`), `sr2_app.h` |

## Phase 0: live Lua console (1-2 sessions)

Blocker: guest setjmp/longjmp are not configured, so any Lua error corrupts the host stack.

1. In the generated code open `sub_829C93B0` (lua_pcall). Follow its call to luaD_pcall, then to
   luaD_rawrunprotected. Public Lua 5.0 source shape: it links a jump buffer into `L->errorJmp`, calls
   `setjmp(buffer)`, and if that returned 0 calls the function pointer. So: a `bl` whose r3 is a stack
   address, followed by a compare of r3 with 0 and an indirect call. That `bl` target is setjmp. (R)
2. longjmp: find luaD_throw (called from lua_error and the error paths; it stores a status into the
   current jump record then calls a no-return function with r4 = 1). That target is longjmp. (R)
3. Cross-check both with the TFU1 signatures (`tfu2-recomp\tools\sigmatch.py`, TFU1 setjmp `0x8281ADF0`,
   longjmp `0x8281BF80`) and with the "longjmp calls RtlUnwind, setjmp sits near it" heuristic. Two
   independent methods must agree before the manifest is touched.
4. Add `setjmp_address` / `longjmp_address` to `sr2_manifest.toml` `[entrypoint]`, back up the manifest,
   regenerate, rebuild. Build must show 0 "Unresolved".
5. Port the TFU console: queue a chunk from the frame timer hook, run it with luaL_loadbuffer + lua_pcall
   on the game state, restore the stack with lua_settop (never an absolute top pointer). File loop:
   `run\lua_in.txt` -> `logs\lua_out.txt`. Lua 5.0 differences from the TFU 5.1 console: no `#` operator,
   no `%` operator, vararg is `arg`.
   CORRECTED after the first session: SR2 has no `table` library (`table.getn` fails), and reading an
   undefined global is an error (set up in the game's `system_lib.lua`). Never probe for a function by
   reading its name; look it up in the globals list the console already dumped.

**Gate:** a deliberate syntax error and a deliberate runtime error both come back as text with the game
still running, 5 times each. Then `teleport` or `set_time_of_day` runs from the console.
**If no setjmp is there** (Lua built with C++ exceptions): stop, do not force it. Call natives directly
from the frame hook with a hand-built Lua stack instead, and report.

## Phase 1: Force Push v1 (2-4 sessions)

Vehicles first, because the velocity write is already proven (car jump, doc 66).

1. `Powers` tab in the dev menu + a pad chord (suggest hold LB + tap X; confirm it does not collide with
   an SR2 binding). Chord is read in the pad override and swallowed.
2. On trigger, on the game thread: walk all 4,096 object-table slots. For each valid object of type 5
   with body ready: `d = pos - playerPos`; skip if `|d| > range` (default 25 m) or
   `dot(normalize(d), forward) < cos(35 deg)`; skip the player's own vehicle unless a toggle says otherwise.
3. Write linear velocity `= normalize(d) * strength * falloff + up * lift`, and a small angular kick.
   Strength, lift, range, cone as menu sliders. Log `push: N bodies hit, M skipped (not ready)`.
4. **Known risk: sleeping bodies.** Parked cars may be deactivated in the physics world, and a velocity
   written to a sleeping body may do nothing. Test on a parked car first. If it does not move: find the
   activation call (trace what the engine does when another car hits a parked one, or what
   `sub_827AD440` vehicle teleport does to wake it) before tuning anything else.
5. NPCs: find the human type value (read the player's own +0x4C). `character_ragdoll` is confirmed as a
   callable Lua function in this build (its arguments and effect are U; take the call shape from the
   game's own scripts). Ragdoll the NPCs in the cone through the
   console/native, then locate their bodies. If the ragdoll bodies cannot be found in two sessions, fall
   back to ragdoll + whatever explosion-style fling native our own map has.
6. Camera shake and a sound are polish; only after the gate.

**Gate:** from a button press, a parked car and a moving car both fly out of the cone, 10 times, no crash,
no effect on anything behind the player. NPC gate separately: three pedestrians ragdoll and move away.

## Phase 2: the Starkiller kit (1-2 weeks)

Each is its own commit and its own menu row. Stop after any that fails twice.

| Power | Mechanism | Odds |
|---|---|---|
| Repulse | Push with a 360 degree cone and more lift | high once Push works |
| Lightning | Damage tick + an existing shock/fire effect on targets in a narrow cone. Needs a damage native and an effect native from our own map (U) | medium |
| Grip | Pick the body nearest the crosshair; each frame servo its velocity toward a point N metres in front of the camera; release = Push | ~50% |
| Dash | Player velocity burst along forward. Needs the player's own movement/velocity field (not mapped yet) | medium |
| Double jump | Same field, upward, once per airtime | medium |
| Look | Darkest predefined outfit via `customization_outfit_wear` (`0x8274C410`); a sword-class melee weapon from the 64-entry weapon table | high |
| Input | Map TFU's action names onto the chords, so the same layout works in both games | high |

**Gate / stopping point:** Hayden plays 15 minutes in the city with the kit on. If gameplay was the goal,
the crossing is done here.

## Phase 3: capture Starkiller inside the TFU recomp (1-2 weeks)

In `tfu-recomp`, in the SDK's draw path: identify the player's skinned draws (by vertex count / texture
hash while standing in a training room), dump vertex and index buffers with the vertex fetch layout,
the textures after untiling, and the vertex-shader bone-palette constants. Write a local glTF with skin.
Output stays in `dumps\`, never committed.
**Gate:** the model opens correctly skinned in Blender. Fallback: rigid per-bone parts.

## Phase 4: pose recorder (3-5 sessions)

Drive TFU with the existing virtual input (`sub_825C3038`: Dash 24, Jump 17, SaberSwing 21, ForcePush 33,
ForceLightning 36, ForceRepulse 65) and record per-frame bone palettes to clip files: idle, run, jump,
fall, swing chain, push, lightning, repulse.
**Gate:** clips play back in a viewer without drift.

## Phase 5: host-side renderer in SR2 (2-4 weeks to visible, +2-4 for animation)

1. Find SR2's camera (view + projection) in guest memory. Check the depth compare direction on the world
   pass; do not assume reversed Z.
2. The fast render path (RTV/DSV) is already the default here, which is what this needs.
3. Small skinned-mesh draw in the D3D12 backend, injected after the opaque world pass, using the game's
   depth target. One directional light tinted from the time-of-day segment (`0x838ADF08`).
4. Hide the SR2 player model; SR2 keeps driving position, collision and combat.
5. Pick clips from SR2 player state (speed, airborne, melee, power fired).

**Gates:** (a) a static T-pose model follows the player and is hidden correctly by walls and cars;
(b) it runs and swings. Odds: ~60% for (a), ~40% for (b).

## Parked

- Pose bridge (TFU running beside SR2, live bone poses over shared memory): only after Phase 5a.
- SR2 character-mesh conversion: only if a public tool starts writing rigs and morphs.
- Checking Havok versions in both images: cheap string search, low value. Do it only if Grip needs it.
