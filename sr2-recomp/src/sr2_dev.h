// Saints Row 2 recomp: state shared between the dev menu (drawn on the UI thread, sr2_app.h)
// and the game-thread hooks (sr2_hooks.cpp). The menu only posts requests; the game's own
// code is only ever called from the game's main thread, in the frame timer hook.
#pragma once

#include <atomic>
#include <cstdint>

namespace sr2dev {

// The game's cheats (mapped 2026-11-30 from the Lua function cellphone_activate_cheat, native
// at 0x8248F0B8, and from sub_823933C0, which unlocks a cheat by id):
//   master list  0x839F0198, entries of 0x68 bytes, count (int) at 0x83783BA8. Loaded from
//                cheats.xtbl at boot. Entry: +0 can be toggled, +1 active now, +8 id.
//   0x8308DF28   the phone book: pointers to the entries the player has unlocked by dialing
//                them, count at +0x300. Empty on a fresh save, so the menu uses the master
//                list instead.
//   sub_823950E0(entry, 1, 0)   activate (what sub_82396608(index) calls after its sound)
//   sub_82395228(entry, 1, 0)   switch an active toggle cheat off
inline constexpr uint32_t kCheatList = 0x839F0198;
inline constexpr uint32_t kCheatEntrySize = 0x68;
inline constexpr uint32_t kCheatCount = 0x83783BA8;
inline constexpr uint32_t kCheatMax = 512;

// Controller: the pad hook publishes the raw buttons here and, while the menu is open,
// hides the pad from the game. Click both sticks (L3 + R3) to open or close the menu.
inline std::atomic<uint32_t> pad_buttons{0};
inline std::atomic<bool> menu_open{false};

// Vehicles (mapped 2026-11-30 from the vehicle cheat: parser at 0x82395F80, handler 0x82393CF0):
//   vehicle info table: 0x84139CD0, entries of 0x7D0 bytes, count (int) at 0x83785D98,
//          name hash at +0x98. This is every vehicle in the game; a vehicle id is its index.
//          sub_827EFD58(name hash*) -> id.
//   variants: *(0x83785D70) + id * 12 -> { hash array*, ?, count }. Variants are the special
//          versions of a vehicle (gang, police, mission and boss builds).
//          sub_827D2520(info entry*, variant name) -> variant index, -1 = default.
//   pending cheat vehicle at 0x82B8EE74: +0 state (0 idle, 1 requested, 2 waiting for the
//          model), +4 vehicle id, +8 variant, +0xC object handle. The cheat handler just
//          writes id, variant and state = 1.
//   sub_823962D8             per-frame tick of that state. State 1 -> sub_823963A0, which
//                            creates the car at a fixed hidden spot, hides it, and state 2
//                            (sub_823964B0) moves it into the garage ("added to your garage").
//                            Stage 2 only runs once the hidden car's model has streamed in
//                            (byte at object +0x84D8); it ends with object->vtable[4](obj, 0)
//                            = destroy. Object table: 0x835924A0, 16-byte slots, index = low
//                            12 bits of the handle, pointer at +0xC.
//   sub_827EE508(7, 2, id, pos*, orient*, 0, 0x82BE0000, variant, f1 = 0, 5 zero stack args)
//                            the create call. pos = 3 floats, orient = 3x3 floats.
//   Objects: +0x14 position, +0x20 orientation (3 rows; third row is forward),
//            +0x44 handle, +0x4C type (5 = vehicle). Local player object: *(0x835B8C18).
//   (0x83782F00 / 0xD8 with sub_821E5A30 is a different, smaller list used by another cheat
//   type; the first Vehicles tab used it by mistake and was never exercised.)
inline constexpr uint32_t kVehicleInfo = 0x84139CD0;
inline constexpr uint32_t kVehicleInfoSize = 0x7D0;
inline constexpr uint32_t kVehicleCount = 0x83785D98;
inline constexpr uint32_t kVehicleVariants = 0x83785D70;
inline constexpr uint32_t kVehicleMax = 1024;
inline constexpr uint32_t kVehiclePending = 0x82B8EE74;
inline constexpr uint32_t kLocalPlayer = 0x835B8C18;

// Request = vehicle id | ((variant + 1) << 16); variant -1 is the default build.
inline std::atomic<int> vehicle_request{-1};
inline std::atomic<bool> spawn_in_front{true};     // false = the cheat's own garage behaviour
inline std::atomic<int> cheat_request{-1};     // index to trigger on the next game frame
inline std::atomic<int> fps_cap_override{-1};  // -1 = use SR2_FPS_CAP


// Weapons (mapped 2026-11-30 from the weapon cheat handler sub_82393E48):
//   weapon table: pointer at 0x8370CD4C, count (int) at 0x8370CD50, entries of 0x498 bytes,
//          +0 pointer to the internal name. Loaded from weapons.xtbl. sub_82889138(name)
//          finds an entry by name.
//   sub_82393E48(r3 = pointer to a name pointer)   the "give weapon" cheat: looks the name
//          up, puts the weapon in the local player's inventory and fills its ammo. The menu
//          calls it with a name pointer taken from the table, so every entry can be given,
//          including the ones no cheat or shop offers.
inline constexpr uint32_t kWeaponTablePtr = 0x8370CD4C;
inline constexpr uint32_t kWeaponCount = 0x8370CD50;
inline constexpr uint32_t kWeaponSize = 0x498;
inline constexpr uint32_t kWeaponMax = 256;
inline std::atomic<int> weapon_request{-1};  // index into the weapon table
// Vehicle-mounted weapons on foot. Weapon entry fields (found by comparing entries of the
// loaded table, 2026-12-05): +0x20..0x28 animation set, +0x30 category, +0x34 class
// (0x16 = vehicle), +0x38 ammo type, +0x3C inventory slot (8 = vehicle), +0x40 hand model
// (0 for vehicle weapons), +0x230 projectile, +0x2BC..0x2CC held-weapon animation data,
// +0x30C spray settings. When on, each vehicle weapon borrows those "how it is held" fields
// from a hand weapon (rocket launcher, rifle or fire extinguisher) and keeps its own firing
// data; off puts the shipped values back.
inline std::atomic<bool> veh_onfoot{true};  // on by default since 2026-12-05
inline std::atomic<bool> veh_onfoot_dirty{true};

// Unlockables, the game's reward list (mapped 2026-11-30 from the unlockables.xtbl loader
// sub_823D97C8):
//   list 0x83A27698, entries of 0xD0 bytes, count (int) at 0x8309F188, at most 150.
//          +0 name hash, +4 type, +0xAC / +0xB0 display name and description, +0xB8
//          category, +0xC4 unlocked (byte).
//   sub_823D9CD0(r3 = pointer to a name hash)   award one: sound, then onto a queue of 7
//          (count at 0x8309F148). The per-frame tick sub_823D9B18 takes one off the queue
//          when the HUD is free, grants it and sets +0xC4.
//   sub_826EC8F0()   the body of the script function shop_unlock_all.
inline constexpr uint32_t kUnlockList = 0x83A27698;
inline constexpr uint32_t kUnlockSize = 0xD0;
inline constexpr uint32_t kUnlockCount = 0x8309F188;
inline constexpr uint32_t kUnlockMax = 150;
inline constexpr uint32_t kUnlockQueueCount = 0x8309F148;
inline std::atomic<int> unlock_request{-1};       // index into the list
inline std::atomic<bool> unlock_all{false};       // feed every locked entry through the queue
inline std::atomic<bool> shops_unlock_request{false};

// World settings. These are the globals the cutscene events "City Render Fade Dist Scale",
// "Far Clip" and "City Shadow Dist" write (handlers 0x823F42A8, 0x823F3598, 0x823F3500,
// from the event table at 0x8204AFEC):
//   0x82B7783C float  fade distance scale for city objects, 1.0 as shipped. The compare is
//                     on squared distances, so 2x the distance is a scale of 4.
//   0x82B76B54 float  far clip, 10000 as shipped.
//   0x82B64224 float  shadow distance override, -1 = use the time of day's own (125 by
//                     day, 60 at night in time_of_day.xtbl).
// The menu stores what it wants here; the frame hook writes it while "world_dirty" is set
// or the value is not the shipped one (a cutscene may write these too).
inline constexpr uint32_t kFadeScale = 0x82B7783C;
inline constexpr uint32_t kFarClip = 0x82B76B54;
inline constexpr uint32_t kShadowDist = 0x82B64224;
inline std::atomic<float> draw_distance{1.0f};   // multiplier on distance, 1 = as shipped
inline std::atomic<float> far_clip{10000.0f};
inline std::atomic<float> shadow_dist{-1.0f};
inline std::atomic<bool> world_dirty{false};

// Car jump (mapped 2026-12-04 from the script function get_vehicle_speed, native 0x8272BF18):
//   character +0xD64            handle of the vehicle the character is in, 0 on foot
//   object table 0x835924A0     16-byte slots, index = handle & 0xFFF, object pointer at +0xC
//   vehicle +0x84D8 (byte)      1 once its physics body exists
//   vehicle +0x554              pointer to the physics rigid body
//   body +0x1A0                 linear velocity, 4 floats (x, y, z, w); y is up.
//                               sub_827AADF8(vehicle, out) copies it; sub_827AAD20 turns it
//                               into the speed the script sees.
// The jump adds to the y velocity of the car the player is in, so the physics engine does
// the rest (arc, landing, suspension). Left stick click or J; strength in the World tab.
//   body +0x1B0                 angular velocity, same layout (sub_827AAE60 copies it).
inline constexpr uint32_t kObjectTable = 0x835924A0;
inline constexpr uint32_t kCharVehicleHandle = 0xD64;
inline constexpr uint32_t kVehicleBodyReady = 0x84D8;
inline constexpr uint32_t kVehicleBody = 0x554;
inline constexpr uint32_t kBodyVelocity = 0x1A0;
inline std::atomic<bool> car_jump_request{false};
inline std::atomic<float> car_jump_speed{7.0f};  // metres per second added upward
// Air control: while sub_827B11B8(vehicle) says the car is airborne, the left stick pushes
// it forward / back / sideways (relative to the car) at this many m/s^2. 0 = off.
inline std::atomic<float> air_control{25.0f};
inline std::atomic<int> pad_lx{0}, pad_ly{0};  // left stick, -32768..32767
inline std::atomic<int> pad_lt{0};             // left trigger, 0..255 (the jump button)

// Colour grading (mapped 2026-12-04 from the time_of_day.xtbl loader sub_821DA630 and the
// per-segment parser sub_821D92E0):
//   segments: 0x838ADF08, 0x250 bytes each, count (int) at 0x83782EE0, at most 32 (8 on disc).
//   +0x218 / +0x21C / +0x220  tint colour r, g, b (already multiplied by Tint_Multiplier)
//   +0x224 saturation, +0x228 brightness, +0x22C contrast
// As shipped the game desaturates the picture (0.45 to 0.65) and tints it orange by day and
// blue at night. Mode 0 leaves that alone, 1 moves half way to neutral, 2 is neutral
// (saturation 1, grey tint of the same brightness). The shipped values are kept on the host
// and written back for mode 0.
inline constexpr uint32_t kTodSegments = 0x838ADF08;
inline constexpr uint32_t kTodSegmentSize = 0x250;
inline constexpr uint32_t kTodCount = 0x83782EE0;
inline std::atomic<int> grading_mode{0};
inline std::atomic<bool> grading_dirty{false};

// Screen vignette (found 2026-12-04 in a RenderDoc capture: draw 3048 of the last colour
// pass multiplies a 256x256 mask over the whole frame before the HUD). It is the UI
// document "vignette" (vignette.vint_doc: bitmap vig_day, 640x480, multiply_alpha).
//   sub_823DC828(r3 = show)   the game's own switch: finds the document and its object and
//                             sets the object's visibility.
// With vignette_off set, the game's own calls are forced to "hide" and the hook repeats the
// hide once a second, so the overlay stays off.
inline std::atomic<bool> vignette_off{true};
inline std::atomic<bool> vignette_dirty{true};

}  // namespace sr2dev
