# Starkiller in SR2: live bridge addendum (both games running)

Written 2026-12-05 18:55. Extends `STARKILLER_PLAN.md` (project doc 68). Read that first.

Goal change (Hayden, 18:52): be Starkiller with his real animations and his real sounds, not a costume
with rebuilt powers and not canned clips.

Status when written: Phase 0 committed. Phase 1 Force Push throws parked and moving cars in automated
runs (parked cars needed a Havok `hkpEntity::activate` before the velocity write). Hand gate still open.

## Answer

Running both games at once works and is the only way to get his real animation system and sounds.
It works as a **pose bridge**: TFU runs hidden as the animation and sound engine, SR2 draws him and owns
the world. It does not work as a pixel bridge (TFU's picture pasted over SR2); that stays off the plan.

## Who owns what

| Thing | Owner | How it crosses |
|---|---|---|
| World, camera, collision, position, NPCs, vehicles, damage | SR2 | stays in SR2 |
| Starkiller's mesh on screen | SR2, our own renderer (Phase 5) | mesh captured once from TFU (Phase 3) |
| Which animation plays, blending, saber and Force move timing | TFU, second process | bone poses per frame over shared memory |
| Power fired / swing landed | TFU detects, SR2 applies | event flags over shared memory -> the Phase 1-2 powers |
| His sounds (saber, effort, power sounds) | TFU process audio | plays directly; music and ambience muted |
| Pad | both read the same controller | SR2 keeps hiding the chord buttons from its own game |

TFU side: a training room, window hidden, render scale at minimum, player held near the room centre,
poses sent relative to his root so SR2 decides where he stands.

## What you get, and what stays wrong

Get: his actual run, jump, saber combos, Force poses, driven live by the stick and buttons; his saber and
power sounds; powers whose SR2 effect fires on the same frame as his animation.

Stays wrong in the first working version:
- Foot sliding. TFU's run speed and SR2's movement speed differ.
- The saber touches nothing. Hits on SR2 people and cars are arcs applied as numbers.
- No story voice lines on their own. They belong to TFU cutscenes and levels. Specific cues can probably
  be fired through TFU's audio bindings (cue-play names exist in the 1,588-binding list; signatures U).
- Lighting on him is ours, not SR2's. He will look slightly pasted on.
- TFU logic runs at 30 Hz; poses need interpolating to SR2's 60.
- Vehicles, swimming, ragdoll: SR2's own character has to take over for those.

## Revised order after Phase 2

| Step | What | Effort | Odds | Gate |
|---|---|---|---|---|
| S | Spike: both recomps running at once on the one pad. Measure both frame rates. Check TFU accepts pad input with its window unfocused and that two instances do not collide (user data, sockets) | 1 session | 80% | SR2 holds 60, TFU holds 30 logic; both respond to the pad |
| 3 | Capture mesh, textures, skeleton in the TFU recomp (unchanged) | 1-2 weeks | 70% | Correctly skinned in Blender |
| 4 | Pose tap in TFU: one hook that reads the bone palette every frame and writes it to a file (for testing) or to shared memory (live). Replaces the canned-clip recorder | 3-5 sessions | 75% | Recorded poses replay on the captured mesh without drift |
| 5a | Our renderer in SR2: static model follows the player, hidden correctly by walls and cars | 2-4 weeks | 60% | Seen in game |
| 6a | Live poses from the running TFU process drive the model in SR2 | 1-2 weeks | 60% given 3, 4, 5a | He runs and swings in Stilwater from the pad |
| 6b | TFU events trigger the SR2 powers and melee arcs | 1 week | 70% given 6a | Push animation and flying cars on the same frame |
| 6c | Sound: mute TFU music/ambience, keep his; fire chosen voice cues from events | 1 week | 50% | His sounds, nothing else from TFU |

Chained odds for "live Starkiller running and swinging in Stilwater" (3 x 4 x 5a x 6a): about 20%.
About 6-10 weeks of evenings. Each step is useful or a clean stop on its own.

Do S right after the Phase 1 gate. It is one session and it decides whether the rest is worth starting.

## Rules added

- Phase 2's powers must be callable as functions (`push(direction)`), not only from the chord, so step 6b
  can fire them from TFU events.
- The console's test pad injector stays off unless an env var turns it on. It ships in the public repo.
- Shared-memory layout is original code and versioned; nothing from either disc passes through it except
  numbers (poses, flags).
