# Starkiller MVP: his model in Saints Row 2, moving and dashing

Written 2026-12-05 19:00. This overrides the phase order in `STARKILLER_PLAN.md` and
`STARKILLER_LIVE_BRIDGE.md` until the MVP gate passes. The Rules sections of those files still apply.

## The one goal

Starkiller's real model is on screen in Saints Row 2 where the player is, turns and moves with the
player, and dashes on a button.

## Cut until the gate passes

Animation. Skinning in SR2. Good lighting. Sounds. Both games running at once. Pedestrian push, Repulse,
Lightning, Grip. Menu polish. He will be a gliding statue. That is the accepted bare minimum.

## Shared contract between the two tracks

- Folder `E:\Projects\Codex\starkiller\` (outside both repos, never committed, never uploaded).
- `starkiller.obj` + `starkiller.mtl` + PNG textures. Triangles, one object per draw, metres or a stated
  scale, a `README.txt` saying up axis, forward axis, handedness, scale, and which pose it is.
- SR2 reads the folder from `SR2_STARKILLER_DIR` (default the path above). Folder missing = feature off
  with one log line. The public repo ships the loader only.

## Track A: capture, in the TFU repo (`E:\Projects\ForceUnleashed\tfu-recomp`)

Patch only TFU's own SDK copy. If the SDK tree is shared with another project, make a private copy first
(the TFU2 repo's `Get-Sdk.ps1` pattern).

1. Frame dump: an env switch plus a hotkey that dumps every draw of one frame from the Xenos draw path:
   decoded vertex streams (position, normal, uv, bone indices and weights), indices, primitive type,
   bound textures after untiling as PNG, vertex-shader float constants, shader hashes. Local `dumps\`.
2. Find his draws. Load a training room through the Lua console so the scene is nearly empty. Dump one
   frame as Starkiller and one after the existing costume swap; the draws whose meshes and textures
   change are the player.
3. Export, cheapest first, stop at the first one that looks right:
   a. Raw vertex positions as they sit in the buffers (bind pose). A T-pose statue is acceptable.
   b. If positions are quantized or scattered: read the translated vertex shader for the decompression
      scale/offset constants and apply them.
   c. Stretch only: bake the captured bone palette on the CPU for a natural idle pose.
4. Self-check without Hayden: render a preview PNG of the OBJ (Blender is installed; run it headless)
   and look at it. Then write the contract files.

**Gate A:** the preview PNG is recognisably him, textured, with the saber hilt if it was drawn.
Hayden opens the OBJ once to confirm.

## Track B: draw and dash, in the SR2 repo (`E:\Projects\SaintsRow`)

Do not wait for Track A. Use a placeholder OBJ (a 1.8 m box with a marked front) until the real one lands.

1. Finish Phase 1 as it stands: commit vehicle Force Push, make it callable as a function, test pad
   injector off unless an env var enables it. Skip the pedestrian work.
2. Dash, first, because it needs no rendering: LB + A on foot. Look in our own globals list and object
   layout for the player's movement velocity or a move/teleport call. Fallback: 8 short position steps
   along forward over ~150 ms. **Gate B1:** about 6 m forward per dash, 10 times, and a dash into a wall
   stops at the wall. If the fallback clips through walls, say so and keep looking; do not ship it.
3. Camera: get view and projection for the current frame, from the camera object in guest memory or from
   the vertex-shader constants of a world draw, whichever is found first.
4. Draw v0: placeholder box drawn by our own code at the player's position and facing, at the end of
   the frame, no depth. **Gate B2:** the box stays glued to the player while the camera orbits, at 1x1
   and at 2x2 scale.
5. Draw v1: same draw moved into the frame with the game's depth target bound, after the opaque world
   pass. Check the depth compare direction; do not assume. **Gate B3:** a wall or car hides the box.
6. Hide the SR2 player model (a hide native from our own list, a render flag, or skipping his draws).
   Collision, movement and combat stay SR2's.
7. Load the contract OBJ + PNGs, one directional light, unlit fallback switch.

## MVP gate

Hayden plays: Starkiller statue where the player should be, hidden correctly by walls, turns with the
stick, dashes on LB + A, 60 fps, 10 minutes without a crash. Then commit, and go back to
`STARKILLER_LIVE_BRIDGE.md` for animation.

## Honest numbers

| Piece | Effort | Odds |
|---|---|---|
| Dash | 1-2 sessions | 75% |
| Box glued to the player (B2) | 2-4 sessions | 70% |
| Box hidden by walls (B3) | +2-4 sessions | 65% |
| His mesh out of TFU (A) | 3-6 sessions | 70% |
| Whole MVP | 1-2 weeks of evenings | about 45% |

Not a one-night job. Tonight's realistic ceiling: dash working, a raw TFU frame dump, maybe the box.

## Reporting

Each track reports only at its gates, with a screenshot path. Wrong conclusions stay in the log marked
WRONG. If a track is blocked for two sessions on one step, stop and write down exactly what was tried.

## Track B status log

- 2026-12-05 21:15 **B1 passed** (Hayden in game). Dash = velocity written into the Havok character
  proxy inside the game's own integrate (`sub_8243F948`), measured from the phantom position; stops at
  walls. Rejected methods are listed in `src/sr2_dash.cpp`. Teleport steps went 2 m through a wall: WRONG.
- 2026-12-05 21:35 Power animations: Push plays SR2's "melee grab throw forward" (seen working). "dive"
  for Dash ends lying down; off by default. "throw item", "tackle", "jump sprint start", "move attack a"
  did nothing visible on an unarmed standing player. Powers tab picks them.
- 2026-12-05 21:50 **B2 automated check passed, waiting on Hayden's look.** Camera = `0x82B7A258`
  (camera_look_through native writes it): position +0x2C, 3x3 rows right/up/forward +0x50, FOV +0xBC
  (58), three copies each. The 58 is a horizontal FOV at 4:3 (vertical tan = tan(29°) x 0.75), checked
  against the player's silhouette; reading it as vertical drew the box 20 % small: WRONG; as horizontal
  at 16:9, far too big: WRONG. Box drawn as an ImGui overlay from a game-thread snapshot. Glued while
  orbiting and walking at 1x1 and 2x2: `logs\gate_B2_*.png`.
- Model contract and how Static is built: `E:\Projects\Codex\starkiller\README.txt`; all SR2-side
  notes: `docs\STARKILLER_NOTES.md`.
- 2026-12-06 00:30 **B3 automated check passed, waiting on Hayden's look.** The box is drawn by the GPU
  backend inside the game's frame (SDK `host_overlay.h`, `src/graphics/d3d12/host_overlay_d3d12.cpp`),
  into the main pass (surface 0F0003C0, depth 000101E0, 960x640 guest) right before its depth copy.
  Depth compare checked, not assumed: the main opaque draws use zfunc 6 (GEQUAL) with viewport ZSCALE -1,
  ZOFFSET 1, so depth is reversed through the viewport; the overlay uses the same. The view-projection is
  the game's own (vertex constants c4..c7 of an identity-world draw, recognised by the camera it
  implies). A parked car hides the box placed 7 m ahead (`@statue offset 0 0 7`), at 1x1 and 2x2:
  `logs\gate_B3_*.png`. The ImGui overlay (v0) stays as `@statue mode 1`.
