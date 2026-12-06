// Saints Row 2 recomp: the statue that stands where the player is (docs/STARKILLER_MVP.md,
// Track B steps 3-7). See sr2_statue.cpp.
#pragma once

#include <atomic>
#include <cstdint>

struct PPCContext;

namespace sr2statue {

// SR2_STATUE=0 starts with it off; the Powers tab toggles it.
inline std::atomic<bool> enabled{false};  // off by default; SR2_STATUE=1 starts with it on
// Research switches (console "@cam <copy 0-2> <v|h|4>"): which of the camera object's three
// copies to use, and whether its FOV is horizontal or vertical.
inline std::atomic<int> cam_copy{0};
// 0 = vertical, 1 = horizontal at the window's aspect, 2 = horizontal at 4:3.
inline std::atomic<int> fov_mode{2};

// How it is drawn: 0 = inside the game frame with the game's depth (GPU backend, v1),
// 1 = ImGui overlay on top, no depth (v0), 2 = both. Console "@statue mode <n>", SR2_STATUE_MODE.
inline std::atomic<int> draw_mode{0};

// Test aid (console "@statue offset x y z"): move the box from the player's feet, in the player's
// own axes (x right, y up, z forward), e.g. behind a car to check that the car hides it.
inline std::atomic<float> offset_x{0}, offset_y{0}, offset_z{0};

// One frame's view of the world, captured on the game thread.
struct Snapshot {
  bool valid = false;
  uint32_t frame = 0;
  float cam_pos[3] = {};
  float cam_rows[3][3] = {};  // right, up, forward (world space, y up, left-handed)
  float fov_deg = 58.0f;
  float pos[3] = {};          // player feet
  float rows[3][3] = {};      // player right, up, forward
};
Snapshot Latest();

// Game thread only (frame timer hook).
void Tick(PPCContext& ctx, uint8_t* base);

}  // namespace sr2statue
