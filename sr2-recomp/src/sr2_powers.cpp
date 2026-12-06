// Saints Row 2 recomp: Force powers, built on the game's own physics (docs/STARKILLER_PLAN.md).
//
// Force Push v1 (Phase 1): every vehicle whose body is ready, inside a cone in front of the
// player, gets its rigid body's linear velocity set away from the player plus some lift, and
// a small tumble. The physics engine does the rest.
//
// Guest layout used (see sr2_dev.h for how each was found):
//   *(0x835B8C18)   local player object; +0xD64 handle of the vehicle the player is in
//   0x835924A0      object table, 4096 slots of 16 bytes, object pointer at +0xC; a slot is live
//                   when object+0x44 (its handle) has the slot index in its low 12 bits
//   object          +0x14 position, +0x20 orientation rows (third row +0x38 = forward),
//                   +0x44 handle, +0x4C type (5 = vehicle)
//   vehicle         +0x84D8 byte 1 = physics body ready, +0x554 rigid body pointer
//   rigid body      +0x1A0 linear velocity, +0x1B0 angular velocity (world axes, y up). The
//                   body pointer can be below 0x80000000.
//
// Sleeping bodies: Havok 5.5.0-r1 (version string in the image). A velocity written to a
// deactivated body stays in memory and nothing moves (2026-12-05: parked car, "moved 0.00 m"
// after 60 frames, velocity unchanged). Each body is woken first with hkpEntity::activate,
// sub_82A02510(entity), found 2026-12-05: the only short function reading both m_world (+0x08)
// and m_simulationIsland (+0xB8), offsets taken from the image's own hkClassMember tables
// (hkpEntity +0xB8 simulationIsland, +0xD0 motion; hkpMotion +0xD0 linearVelocity). Its body
// matches Havok's activate(): returns if the island's active bits (island+38, bits 4-5) are
// set, if the motion type (+0xD8) is 7 = fixed, or if there is no world; otherwise zeroes the
// motion's deactivationNumInactiveFrames (+0xDA, +0xDC) and wakes the island. 119 callers.
//
// Every push logs one summary line, and the first bodies it hit are read back 2, 10 and 60
// frames later (velocity now, distance moved), so a body that ignored the write shows up
// as "moved 0.0 m" instead of a silent no-op.

#include "generated/default/sr2_pch.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "sr2_dev.h"
#include "sr2_guest.h"
#include "sr2_lua.h"
#include "sr2_powers.h"

DECLARE_REX_FUNC(sub_82A02510);  // hkpEntity::activate(entity)

namespace {

using sr2guest::Readable;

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
void WrF(uint8_t* base, uint32_t a, float f) {
  uint32_t b;
  std::memcpy(&b, &f, 4);
  b = __builtin_bswap32(b);
  std::memcpy(base + a, &b, 4);
}

struct V3 {
  float x, y, z;
};
V3 RdV3(const uint8_t* base, uint32_t a) { return {RdF(base, a), RdF(base, a + 4), RdF(base, a + 8)}; }
void WrV3(uint8_t* base, uint32_t a, V3 v) {
  WrF(base, a, v.x);
  WrF(base, a + 4, v.y);
  WrF(base, a + 8, v.z);
}
float Len(V3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

constexpr uint32_t kSlots = 4096;
constexpr uint32_t kTypeVehicle = 5;

// Live object in slot i, or 0.
uint32_t SlotObject(const uint8_t* base, uint32_t i) {
  const uint32_t slot = sr2dev::kObjectTable + i * 16;
  const uint32_t obj = Rd32(base, slot + 0xC);
  if (!obj || !Readable(base, obj, 0x50)) return 0;
  const uint32_t h = Rd32(base, obj + 0x44);
  if ((h & 0xFFF) != i) return 0;
  return obj;
}

struct Hit {
  uint32_t obj, body, handle;
  V3 p0, v;
};
std::vector<Hit> g_hits;
uint32_t g_frames_since = 0;

// Island active bits (0 = asleep), or -1 if the island pointer is unreadable.
int IslandActive(const uint8_t* base, uint32_t body) {
  const uint32_t island = Rd32(base, body + 0xB8);
  if (!island || !Readable(base, island + 38, 1)) return -1;
  return (base[island + 38] >> 4) & 3;
}

void Activate(PPCContext& ctx, uint8_t* base, uint32_t body) {
  const PPCContext saved = ctx;
  const uint32_t sp = saved.r1.u32 - 0x100;
  const uint32_t back = __builtin_bswap32(saved.r1.u32);
  std::memcpy(base + sp, &back, 4);  // back chain
  ctx.r1.u64 = sp;
  ctx.r3.u64 = body;
  sub_82A02510(ctx, base);
  ctx = saved;
}

int Push(PPCContext& ctx, uint8_t* base, const sr2powers::PushParams& prm) {
  using namespace sr2powers;
  const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
  if (!player || !Readable(base, player, sr2dev::kCharVehicleHandle + 4)) {
    REXLOG_WARN("Force push: not fired, no local player ({:08X})", player);
    return -1;
  }
  const V3 pp = RdV3(base, player + 0x14);
  V3 fw = RdV3(base, player + 0x38);
  // Push along the ground plane: the cone ignores pitch so a car on a slope still counts.
  float fl = std::sqrt(fw.x * fw.x + fw.z * fw.z);
  if (fl < 0.01f) {
    REXLOG_WARN("Force push: not fired, player forward ({}, {}, {}) has no horizontal part", fw.x, fw.y, fw.z);
    return -1;
  }
  fw = {fw.x / fl, 0.0f, fw.z / fl};
  const uint32_t own = Rd32(base, player + sr2dev::kCharVehicleHandle);
  const float range = prm.range, strength = prm.strength, lift = prm.lift;
  const float cos_cone = std::cos(prm.cone_deg * 3.14159265f / 180.0f);
  const float spin = prm.spin;
  const bool own_ok = prm.own_vehicle;

  const bool wake = prm.wake;
  const uint32_t only = prm.only_handle;
  int asleep = 0;
  int hit = 0, not_ready = 0, too_far = 0, outside = 0, own_skip = 0, bad_body = 0, live = 0;
  std::map<uint32_t, int> types;
  g_hits.clear();
  for (uint32_t i = 0; i < kSlots; ++i) {
    const uint32_t obj = SlotObject(base, i);
    if (!obj) continue;
    ++live;
    const uint32_t type = Rd32(base, obj + 0x4C);
    ++types[type];
    if (type != kTypeVehicle || obj == player) continue;
    const uint32_t handle = Rd32(base, obj + 0x44);
    if (only && handle != only) continue;
    const V3 p = RdV3(base, obj + 0x14);
    const V3 d = {p.x - pp.x, p.y - pp.y, p.z - pp.z};
    const float dist = Len(d);
    if (!only && (dist > range || dist < 0.01f)) { ++too_far; continue; }
    const float hd = std::sqrt(d.x * d.x + d.z * d.z);
    if (!only && (hd < 0.01f || (d.x * fw.x + d.z * fw.z) / hd < cos_cone)) { ++outside; continue; }
    if (handle == own && !own_ok) { ++own_skip; continue; }
    if (!Readable(base, obj + sr2dev::kVehicleBodyReady, 1) || base[obj + sr2dev::kVehicleBodyReady] != 1) {
      ++not_ready;
      continue;
    }
    const uint32_t body = Rd32(base, obj + sr2dev::kVehicleBody);
    if (!body || !Readable(base, body + sr2dev::kBodyVelocity, 0x20)) { ++bad_body; continue; }

    if (!Readable(base, body, 0x1C0)) { ++bad_body; continue; }
    const int awake_before = IslandActive(base, body);
    if (wake) Activate(ctx, base, body);
    const int awake_after = IslandActive(base, body);
    if (awake_before == 0) ++asleep;

    const float fall = only ? 1.0f : 1.0f - 0.5f * (dist / range);  // full strength close by, half at the edge
    const V3 n = dist > 0.01f ? V3{d.x / dist, d.y / dist, d.z / dist} : fw;
    const V3 v = {n.x * strength * fall, n.y * strength * fall + lift, n.z * strength * fall};
    const V3 before = RdV3(base, body + sr2dev::kBodyVelocity);
    WrV3(base, body + sr2dev::kBodyVelocity, v);
    // Tumble about the axis perpendicular to the push (pitch the car away from the player).
    const V3 w = {n.z * spin, (i % 2 ? 0.5f : -0.5f) * spin, -n.x * spin};
    WrV3(base, body + 0x1B0, w);
    ++hit;
    if (g_hits.size() < 8) {
      g_hits.push_back({obj, body, handle, p, v});
      REXLOG_INFO("Force push:   vehicle {:08X} handle {:08X} body {:08X} at {:.1f} m, island active {} -> {}: velocity ({:.1f}, {:.1f}, {:.1f}) -> ({:.1f}, {:.1f}, {:.1f})",
                  obj, handle, body, dist, awake_before, awake_after, before.x, before.y, before.z, v.x, v.y, v.z);
    }
  }
  std::string ts;
  for (auto& [t, c] : types) ts += fmt::format(" {}:{}", t, c);
  REXLOG_INFO("Force push: {} bodies hit ({} were asleep, wake {}), {} skipped (not ready), {} bad body, {} out of range, {} outside cone, {} own vehicle. "
              "player {:08X} type {} at ({:.1f}, {:.1f}, {:.1f}) forward ({:.2f}, {:.2f}); {} live objects, types{}",
              hit, asleep, wake ? "on" : "off", not_ready, bad_body, too_far, outside, own_skip, player, Rd32(base, player + 0x4C), pp.x, pp.y, pp.z,
              fw.x, fw.z, live, ts);
  g_frames_since = 0;
  return hit;
}

void FollowUp(uint8_t* base) {
  if (g_hits.empty()) return;
  ++g_frames_since;
  if (g_frames_since != 2 && g_frames_since != 10 && g_frames_since != 60) return;
  for (const Hit& h : g_hits) {
    if (!Readable(base, h.obj, 0x50) || Rd32(base, h.obj + 0x44) != h.handle) {
      REXLOG_INFO("Force push +{}f: vehicle {:08X} gone", g_frames_since, h.obj);
      continue;
    }
    const V3 p = RdV3(base, h.obj + 0x14);
    const V3 v = Readable(base, h.body + sr2dev::kBodyVelocity, 12) ? RdV3(base, h.body + sr2dev::kBodyVelocity) : V3{0, 0, 0};
    const V3 d = {p.x - h.p0.x, p.y - h.p0.y, p.z - h.p0.z};
    REXLOG_INFO("Force push +{}f: vehicle {:08X} island active {}, moved {:.2f} m (dy {:.2f}), velocity now ({:.1f}, {:.1f}, {:.1f}), written ({:.1f}, {:.1f}, {:.1f})",
                g_frames_since, h.obj, IslandActive(base, h.body), Len(d), d.y, v.x, v.y, v.z, h.v.x, h.v.y, h.v.z);
  }
  if (g_frames_since >= 60) g_hits.clear();
}

}  // namespace

namespace sr2powers {

PushParams CurrentPushParams() {
  PushParams p;
  p.strength = push_strength.load();
  p.lift = push_lift.load();
  p.range = push_range.load();
  p.cone_deg = push_cone.load();
  p.spin = push_spin.load();
  p.own_vehicle = push_own_vehicle.load();
  p.wake = push_wake.load();
  return p;
}

int ForcePush(PPCContext& ctx, uint8_t* base, const PushParams& p) { return Push(ctx, base, p); }

namespace {
std::mutex g_anim_mu;
std::string g_anim[3] = {"melee grab throw forward", "", ""};  // dash: "dive" ends lying down
bool AnimsOffByEnv() {
  static const bool off = [] {
    const char* v = std::getenv("SR2_POWER_ANIMS");
    const bool o = v && v[0] == '0';
    REXLOG_INFO("Power animations: {} (SR2_POWER_ANIMS=0 = none)", o ? "off" : "on");
    return o;
  }();
  return off;
}
}  // namespace

std::string AnimName(Anim which) {
  std::lock_guard lk(g_anim_mu);
  return g_anim[int(which)];
}

void SetAnimName(Anim which, const std::string& name) {
  std::lock_guard lk(g_anim_mu);
  g_anim[int(which)] = name;
}

bool PlayAction(PPCContext& ctx, uint8_t* base, const std::string& name) {
  if (name.empty()) return false;
  static bool env_off_logged = false;
  if (AnimsOffByEnv()) {
    if (!env_off_logged) REXLOG_INFO("Power animation \"{}\" not played: SR2_POWER_ANIMS=0", name);
    env_off_logged = true;
    return false;
  }
  // Names go into a Lua string literal: anim_actions names are letters, digits, spaces, _ - /.
  for (char c : name) {
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '_' || c == '-' || c == '/')) {
      REXLOG_WARN("Power animation \"{}\" not played: unexpected character in the name", name);
      return false;
    }
  }
  // action_play_do(name, anim, morph, force_play, stand_still): force_play so it interrupts
  // whatever the player is doing (ug_lib.lua's action_play wraps the same call).
  const std::string res = sr2lua::Run(ctx, base, "return tostring(action_play_do(\"#PLAYER#\", \"" + name + "\", nil, true))");
  const bool ok = res == "true" || res == "1";  // the native returns 1 / 0
  REXLOG_INFO("Power animation \"{}\": {}", name, ok ? "started" : "not started (" + res + ")");
  return ok;
}

// Research aid (console "@dumpdeep <tag>"): the player object (0x4000 bytes) followed by every
// readable object it points to (0x800 bytes each). File: u32 count, then count x {u32 offset in the
// player, u32 pointer}, then the player bytes, then 0x800 bytes per pointer in the same order.
std::string DumpDeep(uint8_t* base, const std::string& path) {
  const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
  if (!player || !Readable(base, player, 0x4000)) return fmt::format("dumpdeep: player {:08X} unreadable", player);
  std::vector<std::pair<uint32_t, uint32_t>> refs;
  for (uint32_t off = 0; off < 0x4000; off += 4) {
    const uint32_t q = Rd32(base, player + off);
    if (q && !(q & 3) && q != player && q >= 0x40000000u && Readable(base, q, 0x800)) refs.push_back({off, q});
  }
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return "dumpdeep: cannot write " + path;
  const uint32_t n = uint32_t(refs.size());
  std::fwrite(&n, 4, 1, f);
  for (auto& r : refs) std::fwrite(&r, 8, 1, f);
  std::fwrite(base + player, 1, 0x4000, f);
  for (auto& r : refs) std::fwrite(base + r.second, 1, 0x800, f);
  std::fclose(f);
  const V3 pp = RdV3(base, player + 0x14);
  return fmt::format("dumpdeep: {:08X} + {} objects -> {} at ({:.3f}, {:.3f}, {:.3f})", player, n, path, pp.x, pp.y, pp.z);
}

// Research aid (console "@probe"): find Havok rigid bodies hanging off the local player. The
// hkpRigidBody vtable is taken from a live vehicle body; the player object and every object it
// points to (one level) are scanned for pointers to objects carrying that vtable.
std::string ProbePlayer(uint8_t* base) {
  uint32_t vt = 0;
  for (uint32_t i = 0; i < kSlots && !vt; ++i) {
    const uint32_t obj = SlotObject(base, i);
    if (!obj || Rd32(base, obj + 0x4C) != kTypeVehicle) continue;
    if (!Readable(base, obj + sr2dev::kVehicleBodyReady, 1) || base[obj + sr2dev::kVehicleBodyReady] != 1) continue;
    const uint32_t body = Rd32(base, obj + sr2dev::kVehicleBody);
    if (body && Readable(base, body, 4)) vt = Rd32(base, body);
  }
  const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
  if (!vt || !player) return fmt::format("probe: no vehicle body vtable ({:08X}) or no player ({:08X})", vt, player);
  const V3 pp = RdV3(base, player + 0x14);
  std::string out = fmt::format("probe: rigid body vtable {:08X}, player {:08X} at ({:.2f}, {:.2f}, {:.2f})", vt, player, pp.x, pp.y, pp.z);
  int found = 0;
  auto check = [&](uint32_t holder, uint32_t off, uint32_t ptr, int depth) {
    if (!ptr || (ptr & 3) || !Readable(base, ptr, 0x1C0) || Rd32(base, ptr) != vt) return;
    const V3 v = RdV3(base, ptr + 0x1A0), t = RdV3(base, ptr + 0x110);
    REXLOG_INFO("probe: depth {} holder {:08X} +0x{:X} -> body {:08X}: translation ({:.2f}, {:.2f}, {:.2f}) velocity ({:.2f}, {:.2f}, {:.2f}) island active {} motion type {}",
                depth, holder, off, ptr, t.x, t.y, t.z, v.x, v.y, v.z, IslandActive(base, ptr), base[ptr + 0xD8]);
    ++found;
  };
  const uint32_t kScan = 0x4000;
  for (uint32_t off = 0; off < kScan; off += 4) {
    if (!Readable(base, player + off, 4)) break;
    const uint32_t q = Rd32(base, player + off);
    check(player, off, q, 0);
    if (q && !(q & 3) && q != player && Readable(base, q, 0x400)) {
      for (uint32_t o2 = 0; o2 < 0x400; o2 += 4) check(q, o2, Rd32(base, q + o2), 1);
    }
  }
  return out + fmt::format(", {} body pointer(s) found (details in the run log)", found);
}

void Tick(PPCContext& ctx, uint8_t* base) {
  (void)ctx;
  static const bool env_once = [] {
    if (const char* v = std::getenv("SR2_POWERS"); v && v[0]) enabled.store(v[0] == '1');
    if (const char* v = std::getenv("SR2_PUSH_WAKE"); v && v[0] == '0') push_wake.store(false);
    if (const char* v = std::getenv("SR2_PUSH_CHORD"); v && v[0] == '0') chord_enabled.store(false);
    REXLOG_INFO("Powers: {} (off by default; SR2_POWERS=1 or the dev menu turns them on), wake sleeping bodies {} (SR2_PUSH_WAKE=0 = off), "
                "chord hold LB + tap X on foot {} (SR2_PUSH_CHORD=0 = off)",
                enabled.load() ? "on" : "off", push_wake.load() ? "on" : "off", chord_enabled.load() ? "on" : "off");
    return true;
  }();
  (void)env_once;
  {
    const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
    bool foot = false;
    if (player && Readable(base, player, sr2dev::kCharVehicleHandle + 4)) {
      const uint32_t vh = Rd32(base, player + sr2dev::kCharVehicleHandle);
      const uint32_t vo = SlotObject(base, vh & 0xFFF);
      foot = !(vo && Rd32(base, vo + 0x44) == vh && Rd32(base, vo + 0x4C) == kTypeVehicle);
    }
    static int last = -1;
    if (int(foot) != last) {
      REXLOG_INFO("Powers: player {:08X} now {}", player, foot ? "on foot" : "in a vehicle (or no player)");
      last = int(foot);
    }
    on_foot.store(foot, std::memory_order_relaxed);
  }
  FollowUp(base);
  // Test aid: wait for a given vehicle's island to go to sleep, then push only it.
  if (const uint32_t h = push_when_asleep.load()) {
    static uint32_t waited = 0;
    const uint32_t obj = SlotObject(base, h & 0xFFF);
    const bool same = obj && Rd32(base, obj + 0x44) == h;
    const uint32_t body = same && Readable(base, obj + sr2dev::kVehicleBodyReady, 1) && base[obj + sr2dev::kVehicleBodyReady] == 1 ? Rd32(base, obj + sr2dev::kVehicleBody) : 0;
    const int awake = body && Readable(base, body, 0x1C0) ? IslandActive(base, body) : -1;
    if (awake == 0) {
      REXLOG_INFO("Force push: vehicle {:08X} is asleep after {} frames, pushing it", h, waited);
      push_when_asleep.store(0);
      waited = 0;
      push_only.store(h);
      push_request.store(true);
    } else if (!same || ++waited > 90 * 60) {
      REXLOG_WARN("Force push: gave up waiting for vehicle {:08X} to sleep ({} after {} frames)", h,
                  same ? "still awake" : "gone", waited);
      push_when_asleep.store(0);
      waited = 0;
    }
  }
  if (!push_request.exchange(false)) return;
  if (!enabled.load()) {
    REXLOG_INFO("Force push: not fired, powers are switched off");
    return;
  }
  PushParams prm = CurrentPushParams();
  prm.only_handle = push_only.exchange(0);
  if (ForcePush(ctx, base, prm) >= 0) PlayAction(ctx, base, AnimName(Anim::Push));
}

}  // namespace sr2powers
