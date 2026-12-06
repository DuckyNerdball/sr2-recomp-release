// Saints Row 2 recomp: the statue (docs/STARKILLER_MVP.md, Track B).
//
// Camera (found 2026-12-05 21:45, console "@mem 82B7A258 96" in the apartments):
//   0x82B7A258 is the game camera, the object the camera_look_through native (0x82724A58)
//   writes through sub_821A7700(cam+0x2C, cam+0x50, ...).
//   +0x2C, +0x38, +0x44  camera position, three copies (equal once the camera settles)
//   +0x50, +0x74, +0x98  3x3 orientation, three copies, rows right / up / forward
//                         (forward = right x up: the world is left-handed, y up)
//   +0xBC, +0xC0, +0xC4  field of view in degrees (58 on foot)
//   Seen: camera at (755.70, -1.66, 464.74) looking (0.03, -0.16, -0.99) at the player at
//   (755.84, -3.99, 460.75): 4 m behind, 2.3 m above the feet.
// Player: *(0x835B8C18) +0x14 position (feet), +0x20 / +0x2C / +0x38 right / up / forward.
//
// v0 (this file + the overlay in sr2_app.h): the game thread copies both every frame; the UI
// projects a 1.8 m box with these and draws it with ImGui on top of the finished frame, no
// depth. It exists to prove the camera maths before anything is drawn in the GPU backend.

#include "generated/default/sr2_pch.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "sr2_dev.h"
#include "sr2_guest.h"
#include "sr2_statue.h"

namespace {

using sr2guest::Readable;

constexpr uint32_t kCamera = 0x82B7A258;
constexpr uint32_t kCamPos = 0x2C, kCamRows = 0x50, kCamFov = 0xBC;
constexpr uint32_t kCamPosStride = 0x0C, kCamRowsStride = 0x24, kCamFovStride = 4;
constexpr uint32_t kPlayerPos = 0x14, kPlayerRows = 0x20;

uint32_t Rd32(const uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, base + a, 4);
  return __builtin_bswap32(v);
}
float RdF(const uint8_t* base, uint32_t a) {
  const uint32_t b = Rd32(base, a);
  float f;
  std::memcpy(&f, &b, 4);
  return f;
}
bool Finite(const float* v, int n) {
  for (int i = 0; i < n; ++i) {
    if (!std::isfinite(v[i]) || std::fabs(v[i]) > 1e6f) return false;
  }
  return true;
}

std::mutex g_mu;
sr2statue::Snapshot g_snap;
uint32_t g_frame = 0;

}  // namespace

namespace sr2statue {

Snapshot Latest() {
  std::lock_guard lk(g_mu);
  return g_snap;
}

void Tick(PPCContext& ctx, uint8_t* base) {
  (void)ctx;
  static const bool env_once = [] {
    if (const char* v = std::getenv("SR2_STATUE"); v && v[0]) enabled.store(v[0] == '1');
    REXLOG_INFO("Statue: {} (off by default; SR2_STATUE=1 or the dev menu turns it on), v0 = box overlay, no depth", enabled.load() ? "on" : "off");
    return true;
  }();
  (void)env_once;
  ++g_frame;

  Snapshot s;
  s.frame = g_frame;
  static int last_reason = -1;
  int reason = 0;
  const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
  if (!enabled.load()) {
    reason = 1;
  } else if (!player || !Readable(base, player, kPlayerRows + 36)) {
    reason = 2;
  } else if (!Readable(base, kCamera, kCamFov + 12)) {
    reason = 3;
  } else {
    const int c = cam_copy.load() % 3;
    for (int i = 0; i < 3; ++i) {
      s.cam_pos[i] = RdF(base, kCamera + kCamPos + c * kCamPosStride + 4 * i);
      s.pos[i] = RdF(base, player + kPlayerPos + 4 * i);
      for (int j = 0; j < 3; ++j) {
        s.cam_rows[i][j] = RdF(base, kCamera + kCamRows + c * kCamRowsStride + 12 * i + 4 * j);
        s.rows[i][j] = RdF(base, player + kPlayerRows + 12 * i + 4 * j);
      }
    }
    s.fov_deg = RdF(base, kCamera + kCamFov + c * kCamFovStride);
    if (!Finite(s.cam_pos, 3) || !Finite(&s.cam_rows[0][0], 9) || !Finite(s.pos, 3) || !Finite(&s.rows[0][0], 9) ||
        !(s.fov_deg > 5.0f && s.fov_deg < 170.0f)) {
      reason = 4;
    } else {
      s.valid = true;
    }
  }
  if (reason != last_reason) {
    static const char* const kWhy[] = {"drawing", "not drawn: switched off", "not drawn: no local player",
                                       "not drawn: camera object unreadable", "not drawn: camera or player values out of range"};
    REXLOG_INFO("Statue: {}", kWhy[reason]);
    last_reason = reason;
  }
  std::lock_guard lk(g_mu);
  g_snap = s;
}

}  // namespace sr2statue
