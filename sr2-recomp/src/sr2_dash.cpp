// Saints Row 2 recomp: Force Dash (docs/STARKILLER_MVP.md, Track B step 2).
//
// How the player moves (found 2026-12-05, logs\deep_*.bin and run logs 19:10-19:50):
//   player +0x568 -> character controller (game class, vtable 82084974)
//   controller +0x8 -> Havok 5.5 hkpCharacterProxy (vtable 82084810; m_velocity at +0x10 from the
//                      image's own hkClassMember table; mass 79.4, max slope cos 0.342, strength 1000)
//   proxy +0x40 shape phantom (position at phantom +0xD0), +0x150 copy of the last velocity integrated
// The game's character update sub_82441028 puts this frame's velocity in proxy +0x10, then calls
//   sub_8243F948(proxy, cast collector, ..., stepInfo (r7, dt at +8), ..., gravity)
// which sweeps the proxy through the Havok world with it: walls, cars and slopes stop or deflect it.
// (Its body reads proxy +0x30 as a vector too, but that is not the position: it reads 0.)
//
// The dash replaces the horizontal part of proxy +0x10 just before that call (override below)
// until the proxy's shape phantom (proxy +0x40, position at +0xD0; +0x30 is not a position, it
// reads 0) has really moved the distance from where the dash started,
// trimming the last step so it does not overshoot; against a wall it ends after twice the
// open-ground time. (Counting nominal speed x dt instead gave 3.3-7.7 m, 20:05: not every
// integrate call moves the character.) The game keeps
// its own vertical velocity, so gravity and steps still work, and its own collision decides
// where the player ends up. Measured: 6.00 m in open ground; from 4 m and 8 m in front of a wall
// the player stops at the wall (737.20, where walking stops too).
//
// Tried and rejected (WRONG as a dash, kept here so nobody repeats them):
//  - writing the player position (+0x14), the movement speed fields (+0x5AC/+0x5B0) or the
//    controller's velocity copy (proxy +0x150) from the frame hook: overwritten, 0 m.
//  - sub_829EADE0 is not the integrate: it applies the stored velocity to bodies the character
//    touches (it calls hkpEntity::activate). Calling it moved nothing.
//  - stepping the player with the teleport native's warp (sub_8268BB60): 6 m exactly, but it
//    goes 2 m through the wall. Not shipped.
//  - r4 of sub_8243F948 is a collision collector, not the velocity: writing it crashed (19:38).

#include "generated/default/sr2_pch.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

#include "sr2_dash.h"
#include "sr2_powers.h"
#include "sr2_dev.h"
#include "sr2_guest.h"

DECLARE_REX_FUNC(sub_8268BB60);  // character warp, as the teleport native (0x82745008) calls it

namespace {

using sr2guest::Readable;

uint32_t Rd32(const uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, base + a, 4);
  return __builtin_bswap32(v);
}
void Wr32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + a, &v, 4);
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
  Wr32(base, a, b);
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
float Dist(V3 a, V3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }

constexpr uint32_t kPos = 0x14, kOrient = 0x20, kFwd = 0x38;
constexpr uint32_t kController = 0x568, kCtlProxy = 0x8, kProxyVelocity = 0x10, kProxyPhantom = 0x40, kPhantomPos = 0xD0;
constexpr uint32_t kProxyVtable = 0x82084810;

// Shared with the integrate override, which runs on the game's character update thread.
std::atomic<uint32_t> g_proxy{0};     // nonzero while a dash runs: the player's proxy
std::atomic<float> g_vx{0}, g_vz{0};  // dash velocity, horizontal
std::atomic<float> g_dist{0};         // metres to cover
std::atomic<float> g_speed{0};        // m/s
std::atomic<float> g_budget{0};       // seconds of integrate time left before giving up (wall)
std::atomic<bool> g_have_start{false};
std::atomic<float> g_sx{0}, g_sz{0};  // proxy position at the first integrate of the dash
std::atomic<int> g_updates{0};        // integrates the velocity was applied to

// Game thread only.
struct Run {
  bool on = false;
  int frame = 0, after = 0;
  uint32_t player = 0;
  V3 start{};
  float dist = 0;
};
Run g;

void Warp(PPCContext& ctx, uint8_t* base, uint32_t player, V3 pos) {
  const PPCContext saved = ctx;
  const uint32_t sp = (saved.r1.u32 - 0x200) & ~0xFu;
  Wr32(base, sp, saved.r1.u32);  // back chain
  const uint32_t buf = sp + 0x100;
  WrV3(base, buf, pos);
  std::memcpy(base + buf + 12, base + player + kOrient, 36);  // keep the facing
  ctx.r1.u64 = sp;
  ctx.r3.u64 = player;
  ctx.r4.u64 = buf;
  ctx.r5.u64 = buf + 12;
  ctx.r6.u64 = 0;
  ctx.r7.u64 = 1;
  ctx.r8.u64 = 0;
  ctx.r9.u64 = 0;
  ctx.r10.u64 = 0;
  sub_8268BB60(ctx, base);
  ctx = saved;
}

void Start(uint8_t* base) {
  using namespace sr2dash;
  const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
  if (!enabled.load()) {
    REXLOG_INFO("Dash: not fired, dash is switched off");
    return;
  }
  if (g.on) {
    REXLOG_INFO("Dash: not fired, a dash is already running (frame {})", g.frame);
    return;
  }
  if (!player || !Readable(base, player, kController + 4)) {
    REXLOG_WARN("Dash: not fired, no local player ({:08X})", player);
    return;
  }
  const uint32_t ctl = Rd32(base, player + kController);
  const uint32_t proxy = ctl && Readable(base, ctl, 0x10) ? Rd32(base, ctl + kCtlProxy) : 0;
  if (!proxy || !Readable(base, proxy, 0x20) || Rd32(base, proxy) != kProxyVtable) {
    REXLOG_WARN("Dash: not fired, no character proxy (controller {:08X}, proxy {:08X}; in a vehicle?)", ctl, proxy);
    return;
  }
  const V3 fw = RdV3(base, player + kFwd);
  const float fl = std::sqrt(fw.x * fw.x + fw.z * fw.z);
  if (fl < 0.01f) {
    REXLOG_WARN("Dash: not fired, player forward ({:.2f}, {:.2f}, {:.2f}) has no horizontal part", fw.x, fw.y, fw.z);
    return;
  }
  const float dist = std::clamp(distance.load(), 0.5f, 50.0f);
  const float secs = std::clamp(duration_ms.load(), 30.0f, 2000.0f) / 1000.0f;
  const float speed = dist / secs;
  g = Run{};
  g.on = true;
  g.player = player;
  g.start = RdV3(base, player + kPos);
  g.dist = dist;
  g_vx.store(fw.x / fl);
  g_vz.store(fw.z / fl);
  g_dist.store(dist);
  g_speed.store(speed);
  g_budget.store(2.0f * secs);
  g_have_start.store(false);
  g_updates.store(0);
  {
    const uint32_t ph = Rd32(base, proxy + kProxyPhantom);
    const V3 pp = ph && Readable(base, ph + kPhantomPos, 12) ? RdV3(base, ph + kPhantomPos) : V3{};
    REXLOG_INFO("Dash: proxy {:08X} phantom at ({:.2f}, {:.2f}, {:.2f}), player at ({:.2f}, {:.2f}, {:.2f})", proxy, pp.x, pp.y, pp.z, g.start.x, g.start.y,
                g.start.z);
  }
  g_proxy.store(proxy);
  REXLOG_INFO("Dash: {:.1f} m at {:.1f} m/s from ({:.2f}, {:.2f}, {:.2f}) facing ({:.2f}, {:.2f})", dist, speed, g.start.x, g.start.y, g.start.z,
              fw.x / fl, fw.z / fl);
}

}  // namespace

namespace sr2dash {

std::string WarpTo(PPCContext& ctx, uint8_t* base, float x, float y, float z) {
  const uint32_t player = Rd32(base, sr2dev::kLocalPlayer);
  if (!player || !Readable(base, player, 0x60)) return fmt::format("warp: no player ({:08X})", player);
  Warp(ctx, base, player, {x, y, z});
  const V3 p = RdV3(base, player + kPos);
  return fmt::format("warp: player at ({:.2f}, {:.2f}, {:.2f})", p.x, p.y, p.z);
}

void Tick(PPCContext& ctx, uint8_t* base) {
  static const bool env_once = [] {
    if (const char* v = std::getenv("SR2_DASH"); v && v[0]) enabled.store(v[0] == '1');
    REXLOG_INFO("Dash: {} (off by default; SR2_DASH=1 or the dev menu turns it on), chord hold LB + tap A on foot", enabled.load() ? "on" : "off");
    return true;
  }();
  (void)env_once;

  if (request.exchange(false)) {
    Start(base);
    if (g.on) sr2powers::PlayAction(ctx, base, sr2powers::AnimName(sr2powers::Anim::Dash));
  }
  if (!g.on) return;

  const uint32_t player = g.player;
  if (Rd32(base, sr2dev::kLocalPlayer) != player || !Readable(base, player, 0x60)) {
    g_proxy.store(0);
    g.on = false;
    REXLOG_WARN("Dash: player changed or unreadable mid-dash, stopped");
    return;
  }
  const V3 now = RdV3(base, player + kPos);
  if (g_proxy.load()) {
    // Running. The override ends it; a cap stops a dash the game never integrates (cutscene,
    // ragdoll) from waiting forever.
    if (++g.frame > 120) {
      g_proxy.store(0);
      REXLOG_WARN("Dash: no character integrate took the velocity for 120 frames ({} did), stopped", g_updates.load());
    } else {
      REXLOG_INFO("Dash: frame {} at ({:.2f}, {:.2f}, {:.2f}), {:.2f} m", g.frame, now.x, now.y, now.z, Dist(g.start, now));
    }
    return;
  }
  ++g.after;
  if (g.after == 1) sr2powers::PlayAction(ctx, base, sr2powers::AnimName(sr2powers::Anim::DashEnd));
  if (g.after == 1 || g.after == 10) {
    const float d = Dist(g.start, now);
    REXLOG_INFO("Dash: done +{}f at ({:.2f}, {:.2f}, {:.2f}): {:.2f} m of {:.1f}{} ({} integrates, {} frames)", g.after, now.x, now.y, now.z, d, g.dist,
                d < g.dist - 0.5f ? ", stopped short (wall or obstacle)" : "", g_updates.load(), g.frame);
  }
  if (g.after >= 10) g.on = false;
}

}  // namespace sr2dash

extern "C" void __imp__sub_8243F948(PPCContext& ctx, uint8_t* base);
REX_EXTERN(sub_8243F948) {
  const uint32_t proxy = ctx.r3.u32;
  if (proxy && proxy == g_proxy.load(std::memory_order_acquire)) {
    const uint32_t step = ctx.r7.u32;  // hkStepInfo: dt at +8
    float dt = step && Readable(base, step + 8, 4) ? RdF(base, step + 8) : 0.0f;
    if (!(dt > 0.0f && dt < 0.2f)) dt = 1.0f / 60.0f;
    const uint32_t ph = Rd32(base, proxy + kProxyPhantom);
    const V3 p = ph && Readable(base, ph + kPhantomPos, 12) ? RdV3(base, ph + kPhantomPos) : V3{};
    if (!g_have_start.load()) {
      g_sx.store(p.x);
      g_sz.store(p.z);
      g_have_start.store(true);
    }
    const float dx = p.x - g_sx.load(), dz = p.z - g_sz.load();
    const float done = std::sqrt(dx * dx + dz * dz);
    const float left = g_dist.load() - done;
    const float budget = g_budget.load() - dt;
    g_budget.store(budget);
    if (left <= 0.02f || budget <= 0.0f) {
      g_proxy.store(0, std::memory_order_release);  // finished, or held by a wall: the game's own velocity this time
    } else {
      const float speed = std::min(g_speed.load(), left / dt);
      WrF(base, proxy + kProxyVelocity, g_vx.load() * speed);
      WrF(base, proxy + kProxyVelocity + 8, g_vz.load() * speed);
      g_updates.fetch_add(1);
    }
  }
  __imp__sub_8243F948(ctx, base);
}
