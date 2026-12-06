// Saints Row 2 recomp: overrides of recompiled game functions.
//
// The generated code defines every game function twice: __imp__sub_X (the translated
// body) and a weak sub_X that forwards to it. Defining sub_X here replaces the weak one.

#include "generated/default/sr2_pch.h"

#include <cstdio>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

#include <rex/input/input_system.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "sr2_dev.h"
#include "sr2_lua.h"
#include "sr2_dash.h"
#include "sr2_statue.h"
#include "sr2_powers.h"

namespace {

void StoreGuestFloat(uint8_t* base, uint32_t guest_address, float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  bits = __builtin_bswap32(bits);
  std::memcpy(base + guest_address, &bits, 4);
}

// SR2_FPS_CAP: 60 by default. 30 = the game as shipped. 0 = no cap beyond the engine's own.
int FpsCap() {
  static const int cap = [] {
    const char* v = std::getenv("SR2_FPS_CAP");
    if (!v || !*v) return 60;
    int n = std::atoi(v);
    return n < 0 ? 60 : n;
  }();
  const int menu = sr2dev::fps_cap_override.load(std::memory_order_relaxed);
  return menu >= 0 ? menu : cap;
}

// Holds the calling thread until one frame period after the previous call, precisely.
// The engine's own limiter sleeps in whole milliseconds through the kernel, and a few
// milliseconds too long per frame is the difference between 60 and 50 fps (measured 45-52
// with the engine limiter set to 1/60 s, 2026-11-29).
void PaceFrame(int cap) {
  using clock = std::chrono::steady_clock;
  static clock::time_point next = clock::now();
  const auto period = std::chrono::nanoseconds(1000000000LL / cap);
  auto now = clock::now();
  if (now < next) {
#if defined(_WIN32)
    // High-resolution waitable timer (Windows 10 1803+) for all but the last half millisecond.
    static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
    const auto coarse = (next - now) - std::chrono::microseconds(500);
    if (timer && coarse > std::chrono::microseconds(200)) {
      LARGE_INTEGER due;
      due.QuadPart = -(std::chrono::duration_cast<std::chrono::nanoseconds>(coarse).count() / 100);
      if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
        WaitForSingleObject(timer, 50);
      }
    }
#endif
    while (clock::now() < next) {
      std::this_thread::yield();
    }
    next += period;
  } else {
    // Running behind: do not try to catch up, start the next period from now.
    next = now + period;
  }
}

}  // namespace

// sub_829378B8: the engine's per-frame timer (found 2026-11-29 from its reads of the
// frame-time globals at 0x82B6232C..0x82B62344).
//   r3 (low byte) == 1: "frame lock". The frame is held until elapsed time reaches the next
//                       multiple of f1. With V-Sync on in the options f1 is 1/30 s, which is
//                       the 30 fps cap; a guest refresh of 120 Hz or vsync=false in the SDK
//                       does not change it because the wait is on the clock, not on vblanks.
//   0x82B62340: minimum frame time (1/120 s as shipped). Shorter frames sleep until it.
//   0x82B62344: maximum frame time (0.25 s).
// Game logic takes its step from the measured frame time, so it runs at the right speed at
// any rate in that range (41 fps with V-Sync off looked normal).
//
// Here: drop the frame lock, move the engine's minimum frame time out of the way and pace
// frames to the cap with a precise wait. Unlike the lock, that does not fall to 30 the
// moment a frame takes longer than 1/60 s.
extern "C" void __imp__sub_829378B8(PPCContext& ctx, uint8_t* base);
DECLARE_REX_FUNC(sub_823950E0);  // cheat entry (r3), 1, 0: activate
DECLARE_REX_FUNC(sub_827EE508);  // create a vehicle object in the world

static uint32_t LoadGuest32(const uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, base + a, 4);
  return __builtin_bswap32(v);
}
static void StoreGuest32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + a, &v, 4);
}
static float LoadGuestFloat(const uint8_t* base, uint32_t a) {
  const uint32_t bits = LoadGuest32(base, a);
  float f;
  std::memcpy(&f, &bits, 4);
  return f;
}
DECLARE_REX_FUNC(sub_82395228);  // cheat entry (r3), 1, 0: switch a toggle cheat off
DECLARE_REX_FUNC(sub_82393E48);  // "give weapon" cheat: r3 = pointer to a weapon name pointer
DECLARE_REX_FUNC(sub_823D9CD0);  // award an unlockable: r3 = pointer to its name hash
DECLARE_REX_FUNC(sub_826EC8F0);  // script function shop_unlock_all

// Dev menu requests that call into the game with a pointer argument. The argument lives in
// a private frame below the caller's guest stack pointer, the same way the vehicle spawn
// builds its position and orientation.
static void DevMenuGameCalls(PPCContext& ctx, uint8_t* base) {
  const int weapon = sr2dev::weapon_request.exchange(-1);
  const int unlock = sr2dev::unlock_request.exchange(-1);
  const bool shops = sr2dev::shops_unlock_request.exchange(false);
  const bool all = sr2dev::unlock_all.load(std::memory_order_relaxed);
  if (weapon < 0 && unlock < 0 && !shops && !all) return;

  const PPCContext saved = ctx;
  const uint32_t sp = saved.r1.u32 - 0x100;
  const uint32_t arg = sp + 0x60;
  auto call = [&](auto fn, uint32_t r3) {
    ctx = saved;
    StoreGuest32(base, sp, saved.r1.u32);  // back chain
    ctx.r1.u64 = sp;
    ctx.r3.u64 = r3;
    fn(ctx, base);
    ctx = saved;
  };

  if (weapon >= 0) {
    const uint32_t table = LoadGuest32(base, sr2dev::kWeaponTablePtr);
    const uint32_t count = LoadGuest32(base, sr2dev::kWeaponCount);
    const uint32_t player = LoadGuest32(base, sr2dev::kLocalPlayer);
    if (table >= 0x80000000u && uint32_t(weapon) < count && count <= sr2dev::kWeaponMax && player) {
      StoreGuest32(base, arg, LoadGuest32(base, table + sr2dev::kWeaponSize * uint32_t(weapon)));
      call(sub_82393E48, arg);
      REXLOG_INFO("Dev menu: weapon {} given", weapon);
    } else {
      REXLOG_WARN("Dev menu: weapon {} not given (table {:08X}, count {}, player {:08X})", weapon,
                  table, count, player);
    }
  }

  uint32_t count = LoadGuest32(base, sr2dev::kUnlockCount);
  if (count > sr2dev::kUnlockMax) count = 0;
  auto award = [&](uint32_t i) {
    const uint32_t e = sr2dev::kUnlockList + sr2dev::kUnlockSize * i;
    StoreGuest32(base, arg, LoadGuest32(base, e));
    call(sub_823D9CD0, arg);
  };
  if (unlock >= 0 && uint32_t(unlock) < count) {
    if (LoadGuest32(base, sr2dev::kUnlockQueueCount) < 7) {
      award(uint32_t(unlock));
      REXLOG_INFO("Dev menu: unlockable {} queued", unlock);
    } else {
      REXLOG_WARN("Dev menu: unlockable {} not queued, the game's queue of 7 is full", unlock);
    }
  }
  // "Unlock all": one entry per frame, and only while the game's queue has room, so nothing
  // is dropped (the award function silently ignores a full queue).
  static uint32_t cursor = 0;
  if (all) {
    while (cursor < count &&
           base[sr2dev::kUnlockList + sr2dev::kUnlockSize * cursor + 0xC4] != 0) {
      ++cursor;
    }
    if (cursor >= count) {
      REXLOG_INFO("Dev menu: unlock all finished ({} entries)", count);
      cursor = 0;
      sr2dev::unlock_all.store(false);
    } else if (LoadGuest32(base, sr2dev::kUnlockQueueCount) < 6) {
      award(cursor++);
    }
  } else {
    cursor = 0;
  }
  if (shops) {
    call(sub_826EC8F0, 0);
    REXLOG_INFO("Dev menu: shop_unlock_all called");
  }
}
DECLARE_REX_FUNC(sub_827B11B8);  // vehicle (r3) -> 1 if it is in the air

// Screen vignette (see sr2_dev.h). The game's own show/hide calls are forced to "hide"
// while the switch is off.
extern "C" void __imp__sub_823DC828(PPCContext& ctx, uint8_t* base);
REX_EXTERN(sub_823DC828) {
  if (sr2dev::vignette_off.load(std::memory_order_relaxed)) ctx.r3.u64 = 0;
  __imp__sub_823DC828(ctx, base);
}
static void VignetteTick(PPCContext& ctx, uint8_t* base) {
  static const bool env_once = [] {
    if (const char* v = std::getenv("SR2_VIGNETTE"); v && v[0] == '1') {
      sr2dev::vignette_off.store(false);  // SR2_VIGNETTE=1 keeps the game's vignette
    }
    return true;
  }();
  (void)env_once;
  static uint32_t frames = 0;
  const bool dirty = sr2dev::vignette_dirty.exchange(false);
  const bool off = sr2dev::vignette_off.load(std::memory_order_relaxed);
  if (!dirty && !(off && (++frames % 60) == 0)) return;
  if (!LoadGuest32(base, sr2dev::kLocalPlayer)) return;  // not in game yet
  const PPCContext saved = ctx;
  const uint32_t sp = saved.r1.u32 - 0x100;
  StoreGuest32(base, sp, saved.r1.u32);
  ctx.r1.u64 = sp;
  ctx.r3.u64 = off ? 0 : 1;
  __imp__sub_823DC828(ctx, base);
  ctx = saved;
  if (dirty) REXLOG_INFO("Vignette overlay: {}", off ? "hidden" : "shown");
}

// Car jump and air control (see sr2_dev.h). Both change the linear velocity of the physics
// body of the car the player is driving; the physics engine does the rest.
static void CarJumpAndAirControl(PPCContext& ctx, uint8_t* base) {
  using clock = std::chrono::steady_clock;
  static clock::time_point last = clock::now();
  const clock::time_point now = clock::now();
  float dt = std::chrono::duration<float>(now - last).count();
  last = now;
  if (dt > 0.05f) dt = 0.05f;

  const bool jump = sr2dev::car_jump_request.exchange(false);
  const float lx = float(sr2dev::pad_lx.load(std::memory_order_relaxed)) / 32767.0f;
  const float ly = float(sr2dev::pad_ly.load(std::memory_order_relaxed)) / 32767.0f;
  const float air = sr2dev::air_control.load(std::memory_order_relaxed);
  const bool steer = air > 0.0f && (lx * lx + ly * ly) > 0.0625f &&
                     !sr2dev::menu_open.load(std::memory_order_relaxed);
  if (!jump && !steer) return;

  auto ptr_ok = [](uint32_t p) { return p >= 0x40000000u && p < 0xF0000000u; };
  const uint32_t player = LoadGuest32(base, sr2dev::kLocalPlayer);
  const uint32_t handle = ptr_ok(player)
                              ? LoadGuest32(base, player + sr2dev::kCharVehicleHandle) : 0;
  const uint32_t veh = handle
                           ? LoadGuest32(base, sr2dev::kObjectTable + (handle & 0xFFF) * 16 + 0xC)
                           : 0;
  uint32_t veh_handle = 0, veh_type = 0, ready = 0, body = 0;
  if (ptr_ok(veh)) {
    veh_handle = LoadGuest32(base, veh + 0x44);
    veh_type = LoadGuest32(base, veh + 0x4C);
    ready = base[veh + sr2dev::kVehicleBodyReady];
    body = LoadGuest32(base, veh + sr2dev::kVehicleBody);
  }
  const bool ok = ptr_ok(veh) && veh_handle == handle && veh_type == 5 && ready == 1 && ptr_ok(body);
  if (!ok) {
    static uint32_t misses = 0;
    if (jump && misses++ < 12) {  // on foot the trigger lands here every time: keep it short
      REXLOG_WARN("Car jump: not applied. player {:08X} handle {:08X} vehicle {:08X} "
                  "(handle {:08X} type {} ready {}) body {:08X}",
                  player, handle, veh, veh_handle, veh_type, ready, body);
    }
    return;
  }
  const uint32_t v = body + sr2dev::kBodyVelocity;
  if (jump) {
    const float vx = LoadGuestFloat(base, v), before = LoadGuestFloat(base, v + 4),
                vz = LoadGuestFloat(base, v + 8);
    StoreGuestFloat(base, v + 4, before + sr2dev::car_jump_speed.load());
    REXLOG_INFO("Car jump: vehicle {:08X} body {:08X} velocity ({}, {}, {}) -> up {}", veh, body,
                vx, before, vz, LoadGuestFloat(base, v + 4));
  }
  if (steer) {
    // Ask the game whether the car is airborne (the script function
    // get_char_vehicle_is_in_air uses the same call).
    const PPCContext saved = ctx;
    const uint32_t sp = saved.r1.u32 - 0x100;
    StoreGuest32(base, sp, saved.r1.u32);
    ctx.r1.u64 = sp;
    ctx.r3.u64 = veh;
    sub_827B11B8(ctx, base);
    const bool in_air = (ctx.r3.u32 & 0xFF) != 0;
    ctx = saved;
    if (in_air) {
      // Orientation rows at +0x20: first row = the car's right, third row = its forward.
      const float r[3] = {LoadGuestFloat(base, veh + 0x20), LoadGuestFloat(base, veh + 0x24),
                          LoadGuestFloat(base, veh + 0x28)};
      const float f[3] = {LoadGuestFloat(base, veh + 0x38), LoadGuestFloat(base, veh + 0x3C),
                          LoadGuestFloat(base, veh + 0x40)};
      const uint32_t w = body + 0x1B0;  // angular velocity (world axes)
      float av[3] = {LoadGuestFloat(base, w), LoadGuestFloat(base, w + 4),
                     LoadGuestFloat(base, w + 8)};
      float vel[3] = {LoadGuestFloat(base, v), LoadGuestFloat(base, v + 4),
                      LoadGuestFloat(base, v + 8)};
      const bool flight = sr2dev::pad_lt.load(std::memory_order_relaxed) > 60;  // LT held
      const float blend = std::min(1.0f, 8.0f * dt);
      const float a = air * dt;

      // Stick left/right always turns the car: yaw rate about the world up axis is pulled
      // towards a target. Positive = clockwise seen from above.
      const float wy_before = av[1];
      av[1] += (lx * 2.8f - av[1]) * blend;

      if (flight) {
        // Left trigger held: stick up/down tilts the nose. The pitch rate (the part of the
        // angular velocity along the car's right axis) is pulled towards a target; a
        // positive rate about that axis is nose down, so stick up = nose up.
        const float pitch_now = av[0] * r[0] + av[1] * r[1] + av[2] * r[2];
        const float d = (-ly * 2.2f - pitch_now) * blend;
        av[0] += r[0] * d;
        av[1] += r[1] * d;
        av[2] += r[2] * d;
        // The whole velocity, up and down included, swings towards where the nose points
        // and keeps its length: nose up climbs and bleeds speed to gravity, nose down dives.
        const float speed = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
        if (speed > 1.0f) {
          const float along = vel[0] * f[0] + vel[1] * f[1] + vel[2] * f[2];
          const float sign = along >= 0.0f ? 1.0f : -1.0f;
          const float t = std::min(1.0f, 2.5f * dt);
          float n[3];
          float nl = 0.0f;
          for (int k = 0; k < 3; ++k) {
            n[k] = vel[k] / speed + (f[k] * sign - vel[k] / speed) * t;
            nl += n[k] * n[k];
          }
          nl = std::sqrt(nl);
          if (nl > 0.01f) {
            for (int k = 0; k < 3; ++k) vel[k] = n[k] / nl * speed;
          }
        }
      } else {
        // No trigger: flat steering. The horizontal direction of travel follows the nose,
        // stick up/down speeds up or slows down along it.
        const float fl = std::sqrt(f[0] * f[0] + f[2] * f[2]);
        const float speed = std::sqrt(vel[0] * vel[0] + vel[2] * vel[2]);
        if (fl > 0.01f) {
          const float fx = f[0] / fl, fz = f[2] / fl;
          if (speed > 1.0f) {
            const float sign = (vel[0] * fx + vel[2] * fz) >= 0.0f ? 1.0f : -1.0f;
            const float t = std::min(1.0f, 3.0f * dt);
            const float nx = vel[0] / speed + (fx * sign - vel[0] / speed) * t;
            const float nz = vel[2] / speed + (fz * sign - vel[2] / speed) * t;
            const float nl = std::sqrt(nx * nx + nz * nz);
            if (nl > 0.01f) {
              vel[0] = nx / nl * speed;
              vel[2] = nz / nl * speed;
            }
          }
          vel[0] += fx * ly * a;
          vel[2] += fz * ly * a;
        }
      }
      // A small direct sideways shove so left/right answers at once.
      const float rl = std::sqrt(r[0] * r[0] + r[2] * r[2]);
      if (rl > 0.01f) {
        vel[0] += r[0] / rl * lx * 0.6f * a;
        vel[2] += r[2] / rl * lx * 0.6f * a;
      }
      for (int k = 0; k < 3; ++k) {
        StoreGuestFloat(base, v + 4 * k, vel[k]);
        StoreGuestFloat(base, w + 4 * k, av[k]);
      }
      static uint32_t frames = 0;
      if ((frames++ % 120) == 0) {
        REXLOG_INFO("Air control: frame {} {} stick ({}, {}) velocity ({}, {}, {}) yaw rate {} -> {}",
                    frames, flight ? "flight" : "flat", lx, ly, vel[0], vel[1], vel[2], wy_before,
                    av[1]);
      }
    }
  }
}

REX_EXTERN(sub_829378B8) {
  const int cap = FpsCap();
  static bool logged = false;
  if (!logged) {
    logged = true;
    REXLOG_INFO("Frame timer hook active: cap {} fps (SR2_FPS_CAP; 30 = as shipped, 0 = none)", cap);
  }
  // Dev menu (F2): fire the requested cheat here, on the game's own thread, through the
  // same function the in-game phone uses.
  if (const int req = sr2dev::cheat_request.exchange(-1); req >= 0) {
    uint32_t count;
    std::memcpy(&count, base + sr2dev::kCheatCount, 4);
    count = __builtin_bswap32(count);
    if (uint32_t(req) < count && count <= sr2dev::kCheatMax) {
      const uint32_t entry = sr2dev::kCheatList + sr2dev::kCheatEntrySize * uint32_t(req);
      const bool toggle = base[entry] != 0, active = base[entry + 1] != 0;
      const PPCContext saved = ctx;
      ctx.r3.u64 = entry;
      ctx.r4.u64 = 1;
      ctx.r5.u64 = 0;
      if (toggle && active) {
        sub_82395228(ctx, base);
      } else {
        sub_823950E0(ctx, base);
      }
      ctx = saved;
      REXLOG_INFO("Dev menu: cheat {} {}", req, toggle && active ? "switched off" : "activated");
    } else {
      REXLOG_WARN("Dev menu: cheat {} not available (list has {})", req, count);
    }
  }
  // Dev menu: ask for any vehicle and variant exactly as a vehicle cheat does, by arming
  // the game's pending-vehicle state. sub_823964B0 below then places it in front of the
  // player (or the game files it in the garage, if that mode is selected).
  if (const int veh = sr2dev::vehicle_request.exchange(-1); veh >= 0) {
    const uint32_t id = uint32_t(veh) & 0xFFFF;
    const uint32_t variant = (uint32_t(veh) >> 16) - 1;  // 0 -> 0xFFFFFFFF (default)
    const uint32_t count = LoadGuest32(base, sr2dev::kVehicleCount);
    const uint32_t pending = LoadGuest32(base, sr2dev::kVehiclePending);
    if (id < count && count <= sr2dev::kVehicleMax && pending == 0) {
      StoreGuest32(base, sr2dev::kVehiclePending + 4, id);
      StoreGuest32(base, sr2dev::kVehiclePending + 8, variant);
      StoreGuest32(base, sr2dev::kVehiclePending + 0, 1);
      REXLOG_INFO("Dev menu: vehicle {} variant {} requested", id, int32_t(variant));
    } else {
      REXLOG_WARN("Dev menu: vehicle {} not requested (table has {}, pending state {})", id, count,
                  pending);
    }
  }
  DevMenuGameCalls(ctx, base);
  sr2powers::Tick(ctx, base);  // Force powers, SR2_POWERS=0 = off
  sr2dash::Tick(ctx, base);    // Force dash, SR2_DASH=0 = off
  sr2statue::Tick(ctx, base);  // statue camera + player snapshot, SR2_STATUE=0 = off
  sr2lua::Tick(ctx, base);  // live Lua console (run\lua_in.txt), SR2_LUA=0 = off
  CarJumpAndAirControl(ctx, base);
  // Vehicle-mounted weapons on foot (see sr2_dev.h). On by default; SR2_VEH_ONFOOT=0 starts
  // with it off.
  {
    static const bool env_once = [] {
      if (const char* v = std::getenv("SR2_VEH_ONFOOT"); v && v[0] == '0') {
        sr2dev::veh_onfoot.store(false);
        sr2dev::veh_onfoot_dirty.store(false);
      }
      return true;
    }();
    (void)env_once;
    struct Saved { uint32_t entry; uint32_t words[0x498 / 4]; };
    static std::vector<Saved> shipped;
    const uint32_t table = LoadGuest32(base, sr2dev::kWeaponTablePtr);
    const uint32_t count = LoadGuest32(base, sr2dev::kWeaponCount);
    if (sr2dev::veh_onfoot_dirty.load(std::memory_order_relaxed) && table >= 0x80000000u &&
        count && count <= sr2dev::kWeaponMax && LoadGuest32(base, sr2dev::kLocalPlayer)) {
      sr2dev::veh_onfoot_dirty.store(false);
      for (const Saved& sv : shipped) {
        for (uint32_t o = 0; o < sr2dev::kWeaponSize; o += 4) StoreGuest32(base, sv.entry + o, sv.words[o / 4]);
      }
      shipped.clear();
      if (sr2dev::veh_onfoot.load()) {
        auto find = [&](const char* want) -> uint32_t {
          for (uint32_t i = 0; i < count; ++i) {
            const uint32_t e = table + i * sr2dev::kWeaponSize;
            const uint32_t n = LoadGuest32(base, e);
            if (n >= 0x40000000u && n < 0xF0000000u &&
                std::strncmp(reinterpret_cast<const char*>(base + n), want, 32) == 0) return e;
          }
          return 0;
        };
        const uint32_t rifle = find("ak47"), launcher = find("rpg_launcher"), spray = find("fireext");
        uint32_t changed = 0;
        for (uint32_t i = 0; i < count && rifle && launcher && spray; ++i) {
          const uint32_t e = table + i * sr2dev::kWeaponSize;
          if (LoadGuest32(base, e + 0x34) != 0x16 || LoadGuest32(base, e + 0x40) != 0) continue;
          const uint32_t donor = LoadGuest32(base, e + 0x30C)   ? spray
                                 : LoadGuest32(base, e + 0x230) ? launcher
                                                                : rifle;
          Saved sv;
          sv.entry = e;
          for (uint32_t o = 0; o < sr2dev::kWeaponSize; o += 4) sv.words[o / 4] = LoadGuest32(base, e + o);
          shipped.push_back(sv);
          static const uint32_t kRanges[][2] = {{0x20, 0x2C}, {0x30, 0x44}, {0x2BC, 0x2D0}};
          for (const auto& r : kRanges) {
            for (uint32_t o = r[0]; o < r[1]; o += 4) StoreGuest32(base, e + o, LoadGuest32(base, donor + o));
          }
          ++changed;
        }
        REXLOG_INFO("Vehicle weapons on foot: on, {} weapons changed (donors {:08X} {:08X} {:08X})",
                    changed, rifle, launcher, spray);
      } else {
        REXLOG_INFO("Vehicle weapons on foot: off, shipped values restored");
      }
    }
  }
#if defined(_WIN32)
  // Research aid: SR2_DUMP_WEAPONS=1 writes the loaded weapon table (and the first bytes of
  // whatever each entry points at) to sr2_weapons_dump.bin in the working directory, once,
  // a few seconds into the game. Local analysis only; never commit the file.
  {
    static const bool want = [] {
      const char* v = std::getenv("SR2_DUMP_WEAPONS");
      return v && v[0] == '1';
    }();
    static bool done = false;
    static uint32_t frames = 0;
    if (want && !done) {
      const uint32_t table = LoadGuest32(base, sr2dev::kWeaponTablePtr);
      const uint32_t count = LoadGuest32(base, sr2dev::kWeaponCount);
      if (table >= 0x80000000u && count && count <= sr2dev::kWeaponMax &&
          LoadGuest32(base, sr2dev::kLocalPlayer) && ++frames > 300) {
        done = true;
        auto readable = [&](uint32_t g, size_t n) {
          MEMORY_BASIC_INFORMATION mbi;
          const uint8_t* q = base + g;
          if (!VirtualQuery(q, &mbi, sizeof(mbi))) return false;
          if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
          return static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize >= q + n;
        };
        if (FILE* f = std::fopen("sr2_weapons_dump.bin", "wb")) {
          const uint32_t hdr[4] = {0x57325253u, table, count, sr2dev::kWeaponSize};
          std::fwrite(hdr, 4, 4, f);
          std::fwrite(base + table, 1, size_t(count) * sr2dev::kWeaponSize, f);
          uint32_t refs = 0;
          for (uint32_t i = 0; i < count; ++i) {
            for (uint32_t o = 0; o < sr2dev::kWeaponSize; o += 4) {
              const uint32_t v = LoadGuest32(base, table + i * sr2dev::kWeaponSize + o);
              if (v < 0x40000000u || v >= 0xF0000000u || (v & 0xFFFF) == 0 || !readable(v, 48)) continue;
              const uint32_t rec[3] = {i, o, v};
              std::fwrite(rec, 4, 3, f);
              std::fwrite(base + v, 1, 48, f);
              ++refs;
            }
          }
          std::fclose(f);
          REXLOG_INFO("SR2 weapon table dumped: {} entries at {:08X}, {} pointers followed", count,
                      table, refs);
        }
      }
    }
  }
#endif
  VignetteTick(ctx, base);
  // Colour grading (see sr2_dev.h): rewrite the time-of-day segments from the shipped values.
  {
    // SR2_GRADING=1 or 2 picks the colour grading mode at launch (0 = as shipped).
    static const bool env_once = [] {
      if (const char* v = std::getenv("SR2_GRADING"); v && v[0] >= '1' && v[0] <= '3') {
        sr2dev::grading_mode.store(v[0] - '0');
        sr2dev::grading_dirty.store(true);
      }
      return true;
    }();
    (void)env_once;
  }
  if (sr2dev::grading_dirty.exchange(false)) {
    struct Shipped { float r, g, b, sat, contrast; };
    static Shipped shipped[32];
    static uint32_t shipped_count = 0;
    const uint32_t count = LoadGuest32(base, sr2dev::kTodCount);
    if (count == 0 || count > 32) {
      sr2dev::grading_dirty.store(true);  // table not loaded yet: try again next frame
    } else {
      if (shipped_count != count) {
        for (uint32_t i = 0; i < count; ++i) {
          const uint32_t s = sr2dev::kTodSegments + sr2dev::kTodSegmentSize * i;
          shipped[i] = {LoadGuestFloat(base, s + 0x218), LoadGuestFloat(base, s + 0x21C),
                        LoadGuestFloat(base, s + 0x220), LoadGuestFloat(base, s + 0x224),
                        LoadGuestFloat(base, s + 0x22C)};
        }
        shipped_count = count;
        REXLOG_INFO("Grading: shipped segment 0 tint ({}, {}, {}) saturation {}", shipped[0].r,
                    shipped[0].g, shipped[0].b, shipped[0].sat);
      }
      const int mode = sr2dev::grading_mode.load();
      // k: how far the tint moves to neutral. sat: target saturation (0 = keep shipped).
      // con: multiplier on the shipped contrast. Mode 3 "vivid" keeps half the warm/cool
      // tint for mood, pushes colour slightly past neutral and adds contrast for depth.
      const float k = mode == 2 ? 1.0f : (mode == 1 || mode == 3) ? 0.5f : 0.0f;
      const float sat_to = mode == 3 ? 1.15f : 1.0f;
      const float sat_k = mode == 3 ? 1.0f : k;
      const float con = mode == 3 ? 1.12f : 1.0f;
      for (uint32_t i = 0; i < count; ++i) {
        const uint32_t s = sr2dev::kTodSegments + sr2dev::kTodSegmentSize * i;
        const Shipped& o = shipped[i];
        const float grey = (o.r + o.g + o.b) / 3.0f;
        StoreGuestFloat(base, s + 0x218, o.r + (grey - o.r) * k);
        StoreGuestFloat(base, s + 0x21C, o.g + (grey - o.g) * k);
        StoreGuestFloat(base, s + 0x220, o.b + (grey - o.b) * k);
        StoreGuestFloat(base, s + 0x224, o.sat + (sat_to - o.sat) * sat_k);
        StoreGuestFloat(base, s + 0x22C, o.contrast * con);
      }
      REXLOG_INFO("Grading: mode {} written to {} segments", mode, count);
    }
  }
  // Dev menu world settings (see sr2_dev.h). Written every frame while they differ from
  // the shipped values, because cutscene events write the same globals.
  {
    // SR2_DRAW_DIST=<multiplier> sets the draw distance from the launch environment (for
    // hands-off benchmarks); the dev menu can still change it afterwards.
    static const bool env_once = [] {
      if (const char* v = std::getenv("SR2_DRAW_DIST"); v && v[0]) {
        const float m = float(std::atof(v));
        if (m >= 0.25f && m <= 8.0f) {
          sr2dev::draw_distance.store(m);
          sr2dev::world_dirty.store(true);
        }
      }
      return true;
    }();
    (void)env_once;
    const float dd = sr2dev::draw_distance.load(std::memory_order_relaxed);
    const float fc = sr2dev::far_clip.load(std::memory_order_relaxed);
    const float sd = sr2dev::shadow_dist.load(std::memory_order_relaxed);
    const bool dirty = sr2dev::world_dirty.exchange(false);
    if (dirty || dd != 1.0f) StoreGuestFloat(base, sr2dev::kFadeScale, dd * dd);
    if (dirty || fc != 10000.0f) StoreGuestFloat(base, sr2dev::kFarClip, fc);
    if (dirty || sd >= 0.0f) StoreGuestFloat(base, sr2dev::kShadowDist, sd);
    if (dirty) REXLOG_INFO("Dev menu: draw distance {}x, far clip {}, shadow distance {}", dd, fc, sd);
  }
  if (cap != 30) {
    ctx.r3.u64 = 0;  // no frame lock
    // Engine limiter out of the way (1/240 s); the cap is applied here instead.
    StoreGuestFloat(base, 0x82B62340, 1.0f / 240.0f);
    if (cap > 0) {
      PaceFrame(cap);
    }
  }
  __imp__sub_829378B8(ctx, base);
}

// Renderer debugging: SR2_DUMP=<path prefix> writes the guest memory behind the game's
// render-to-texture copies to <prefix>_<address>.bin once, 50 s after the first pad read.
// Needs --readback_resolve=full so the copies exist in guest memory at all. The files are
// the game's own rendered frames: they stay in logs\ (git-ignored) and are never committed.
static void DumpResolvesOnce() {
  static const char* prefix = std::getenv("SR2_DUMP");
  if (!prefix || !prefix[0]) return;
  using clock = std::chrono::steady_clock;
  static const auto start = clock::now();
  static std::atomic<bool> done{false};
  if (done.load() || clock::now() - start < std::chrono::seconds(50)) return;
  if (done.exchange(true)) return;
  struct Region { uint32_t addr, size; };
  static const Region kRegions[] = {
      {0x1DD18000, 1280 * 736 * 4}, {0x1E9E3000, 960 * 640 * 4}, {0x1ED7B000, 960 * 640 * 4},
      {0x1F113000, 960 * 640 * 4},  {0x1F4AB000, 960 * 960 * 4}, {0x1E8A0000, 640 * 384 * 4},
      {0x1E4C0000, 512 * 512 * 4},  {0x1E7C0000, 0x40000},       {0x1E800000, 0x40000},
      {0x1E840000, 0x40000},        {0x1E780000, 0x40000},       {0x1E5C0000, 0x40000},
      {0x1E6C0000, 0x40000},        {0x1E700000, 320 * 192 * 4}, {0x1E990000, 512 * 288 * 2},
      {0x1E490000, 0x30000},        {0x1E740000, 0x18000}};
  auto* mem = REX_KERNEL_MEMORY();
  int ok = 0;
  for (const Region& r : kRegions) {
    char path[600];
    std::snprintf(path, sizeof(path), "%s_%08X.bin", prefix, r.addr);
    if (FILE* f = std::fopen(path, "wb")) {
      std::fwrite(mem->TranslatePhysical<const uint8_t*>(r.addr), 1, r.size, f);
      std::fclose(f);
      ++ok;
    }
  }
  REXLOG_INFO("SR2_DUMP: wrote {} resolve regions to {}_*.bin", ok, prefix);
}

// Cheat vehicles in front of the player (see sr2_dev.h for the state machine).
//
// First version (2026-11-30) replaced stage 1 with a create call at the player's position.
// That only showed vehicles whose model happened to be in memory already (police car, tow
// truck); others were created but never appeared, because nothing waited for streaming.
//
// Now the game's own stage 1 runs untouched: it creates the hidden car and the engine
// streams the model in. The tick only calls stage 2 (sub_823964B0) once that car reports
// itself loaded. Stage 2 as shipped files the car in the garage and destroys it; with
// "spawn in front" on, stage 2 instead creates a second car of the same kind a few metres
// ahead of the player (the model is now in memory, so it appears), then destroys the hidden
// one the same way the original does, and ends the state machine.
// sub_828E5EC8: sets up the sound engine's mixer threads. The game runs it twice: at boot and
// again when the title screen loads, after shutting the first engine down. It re-initialises
// its three static events by writing their headers directly, which on a console also clears
// them. Here the kernel keeps one host event per guest address, and the "mix done" event
// (0x83716C6C) is still set from the old mixer thread's exit. The new engine's first render
// callback then returns before the mix is done, the mixer thread reads that as a shutdown and
// exits, and every later callback waits for ever: no sound from the title screen on.
// Clear the two auto-reset events before the game re-initialises them.
extern "C" void __imp__sub_828E5EC8(PPCContext& ctx, uint8_t* base);
DECLARE_REX_FUNC(__imp__KeResetEvent);
REX_EXTERN(sub_828E5EC8) {
  const PPCContext saved = ctx;
  int cleared = 0;
  for (const uint32_t ev : {0x83716C7Cu, 0x83716C6Cu}) {
    // Only an event the kernel already knows (its signature is in the header).
    const uint32_t sig = LoadGuest32(base, ev + 8);  // 'REX\0'
    if (sig != 0x52455800u && sig != 0x00584552u) continue;
    ctx.r3.u64 = ev;
    __imp__KeResetEvent(ctx, base);
    ++cleared;
  }
  ctx = saved;
  REXLOG_INFO("Audio: sound engine starting, {} stale mixer event(s) cleared", cleared);
  __imp__sub_828E5EC8(ctx, base);
}

extern "C" void __imp__sub_823964B0(PPCContext& ctx, uint8_t* base);
REX_EXTERN(sub_823964B0) {
  const uint32_t state = ctx.r3.u32;
  const uint32_t player = LoadGuest32(base, sr2dev::kLocalPlayer);
  if (!sr2dev::spawn_in_front.load(std::memory_order_relaxed) || !player || !state) {
    __imp__sub_823964B0(ctx, base);
    return;
  }
  const PPCContext saved = ctx;

  // The hidden car, looked up the way the game does it: object table at 0x835924A0, 16-byte
  // slots indexed by the low 12 bits of the handle, object pointer at +0xC.
  const uint32_t hidden_handle = LoadGuest32(base, state + 0xC);
  uint32_t hidden = 0;
  if (hidden_handle) {
    const uint32_t obj = LoadGuest32(base, 0x835924A0 + 0xC + ((hidden_handle << 4) & 0xFFF0));
    if (obj && LoadGuest32(base, obj + 0x44) == hidden_handle && LoadGuest32(base, obj + 0x4C) == 5) {
      hidden = obj;
    }
  }

  // A frame of our own below the caller's, laid out like the original create call's (0xA0)
  // plus room for the position and orientation it reads through pointers.
  const uint32_t sp = saved.r1.u32 - 0x100;
  StoreGuest32(base, sp, saved.r1.u32);
  const uint32_t pos = sp + 0xA0, orient = sp + 0xB0;
  const float fx = LoadGuestFloat(base, player + 0x38), fy = LoadGuestFloat(base, player + 0x3C),
              fz = LoadGuestFloat(base, player + 0x40);
  const float kAhead = 6.0f, kUp = 0.75f;
  StoreGuestFloat(base, pos + 0, LoadGuestFloat(base, player + 0x14) + fx * kAhead);
  StoreGuestFloat(base, pos + 4, LoadGuestFloat(base, player + 0x18) + fy * kAhead + kUp);
  StoreGuestFloat(base, pos + 8, LoadGuestFloat(base, player + 0x1C) + fz * kAhead);
  std::memcpy(base + orient, base + player + 0x20, 36);
  StoreGuest32(base, sp + 0x54, 0);
  base[sp + 0x5F] = 0;
  StoreGuest32(base, sp + 0x64, 0);
  base[sp + 0x6F] = 0;
  StoreGuest32(base, sp + 0x74, 0);
  ctx.r1.u64 = sp;
  ctx.r3.u64 = 7;
  ctx.r4.u64 = 2;
  ctx.r5.u64 = LoadGuest32(base, state + 4);
  ctx.r6.u64 = pos;
  ctx.r7.u64 = orient;
  ctx.r8.u64 = 0;
  ctx.r9.u64 = 0x82BE0000;
  ctx.r10.u64 = LoadGuest32(base, state + 8);
  ctx.f1.f64 = 0.0;
  sub_827EE508(ctx, base);
  const uint32_t handle = ctx.r3.u32;

  // Destroy the hidden car: object->vtable[4](object, 0), as the end of the original stage 2.
  if (hidden) {
    const uint32_t destroy = LoadGuest32(base, LoadGuest32(base, hidden) + 0x10);
    if (destroy) {
      ctx.r1.u64 = sp;
      ctx.r3.u64 = hidden;
      ctx.r4.u64 = 0;
      ctx.ctr.u64 = destroy;
      REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    }
  }
  ctx = saved;
  StoreGuest32(base, state + 0x0, 0);
  StoreGuest32(base, state + 0x4, 0xFFFFFFFF);
  StoreGuest32(base, state + 0x8, 0xFFFFFFFF);
  StoreGuest32(base, state + 0xC, 0);
  REXLOG_INFO("Dev menu: vehicle created in front of the player, handle {:08X} (hidden one {:08X} {})",
              handle, hidden_handle, hidden ? "destroyed" : "not found");
  sr2powers::last_spawned.store(handle);
}

// sub_82396920: marks the session as "cheats used" (called at the end of cheat activation,
// sub_823950E0, for every entry without Dont_Flag_As_Cheating). On the console that blocks
// achievements and tags the save. There are no achievements here, so it does nothing unless
// SR2_CHEAT_FLAG=1 asks for the original behaviour.
extern "C" void __imp__sub_82396920(PPCContext& ctx, uint8_t* base);
REX_EXTERN(sub_82396920) {
  static const bool keep = [] {
    const char* v = std::getenv("SR2_CHEAT_FLAG");
    return v && v[0] == '1';
  }();
  if (keep) __imp__sub_82396920(ctx, base);
}

// Scripted controller for unattended test runs, after sp00nznet/saintsrow's SR_AUTOPLAY (MIT).
// SR2_AUTOCONTINUE=1 taps START at 12 s and 15 s and A at 18 s and 22 s after the game first
// reads the pad: through PRESS START and onto CONTINUE (the patched menu's default), so a test
// run reaches the saved game with nobody at the controller. Unset, this passes straight
// through to the SDK's input system.
// Force Push chord (see sr2_powers.h), and the console's test pad injection, applied to the
// pad state before the game sees it.
static void PadInjectAndChord(rex::input::X_INPUT_STATE* state, uint32_t& result) {
  using clock = std::chrono::steady_clock;
  const long long now_ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(clock::now().time_since_epoch()).count();
  const bool injected = now_ms < sr2powers::pad_inject_until.load(std::memory_order_relaxed);
  if (injected) {
    if (result != 0) {
      std::memset(state, 0, sizeof(*state));
      result = 0;
    }
    state->gamepad.buttons =
        uint16_t(uint16_t(state->gamepad.buttons) | uint16_t(sr2powers::pad_inject.load()));
    if (const int lx = sr2powers::pad_inject_lx.load(), ly = sr2powers::pad_inject_ly.load(); lx || ly) {
      state->gamepad.thumb_lx = int16_t(std::clamp(lx, -32768, 32767));
      state->gamepad.thumb_ly = int16_t(std::clamp(ly, -32768, 32767));
    }
    if (const int rx = sr2powers::pad_inject_rx.load(), ry = sr2powers::pad_inject_ry.load(); rx || ry) {
      state->gamepad.thumb_rx = int16_t(std::clamp(rx, -32768, 32767));
      state->gamepad.thumb_ry = int16_t(std::clamp(ry, -32768, 32767));
    }
  }
  if (result != 0) return;

  enum class St { Idle, Held, Fired, Tap };
  static St st = St::Idle;
  static bool prev_lb = false, prev_x = false, prev_a = false;
  static clock::time_point tap_until{};
  static std::atomic<uint32_t> blocked_logs{0};
  constexpr uint16_t kLB = 0x0100, kX = 0x4000, kA = 0x1000;
  uint16_t b = uint16_t(state->gamepad.buttons);
  const bool lb = (b & kLB) != 0, x = (b & kX) != 0, a = (b & kA) != 0;
  const bool foot = sr2powers::on_foot.load(std::memory_order_relaxed);
  // LB + X = Force Push, LB + A = Force Dash. Each power logs why when it is switched off.
  const bool on = sr2powers::chord_enabled.load(std::memory_order_relaxed) &&
                  (sr2powers::enabled.load(std::memory_order_relaxed) || sr2dash::enabled.load(std::memory_order_relaxed)) &&
                  foot && !sr2dev::menu_open.load(std::memory_order_relaxed);
  switch (st) {
    case St::Idle:
      if (lb && !prev_lb) {
        if (on) {
          st = St::Held;
        } else if (blocked_logs.fetch_add(1) < 40) {
          REXLOG_INFO("Force push chord: LB passed to the game (on foot {}, chord {}, powers {}, menu {})",
                      foot ? "yes" : "no", sr2powers::chord_enabled.load() ? "on" : "off",
                      sr2powers::enabled.load() ? "on" : "off",
                      sr2dev::menu_open.load() ? "open" : "closed");
        }
      }
      break;
    case St::Held:
      if (x && !prev_x) {
        sr2powers::push_request.store(true);
        REXLOG_INFO("Force push chord: LB + X");
        st = St::Fired;
      } else if (a && !prev_a) {
        sr2dash::request.store(true);
        REXLOG_INFO("Force chord: LB + A (dash)");
        st = St::Fired;
      } else if (!lb) {
        if (blocked_logs.fetch_add(1) < 40) REXLOG_INFO("Force push chord: LB released without X or A, tap passed to the game");
        st = St::Tap;
        tap_until = clock::now() + std::chrono::milliseconds(120);
      }
      break;
    case St::Fired:
      if (x && !prev_x && lb) {  // more taps of X / A while LB stays held: again
        sr2powers::push_request.store(true);
        REXLOG_INFO("Force push chord: LB + X (again)");
      }
      if (a && !prev_a && lb) {
        sr2dash::request.store(true);
        REXLOG_INFO("Force chord: LB + A (dash, again)");
      }
      if (!lb && !x && !a) st = St::Idle;
      break;
    case St::Tap:
      if (clock::now() >= tap_until) st = St::Idle;
      break;
  }
  prev_lb = lb;
  prev_x = x;
  prev_a = a;
  if (st == St::Held) b = uint16_t(b & ~kLB);
  if (st == St::Fired) b = uint16_t(b & ~(kLB | kX | kA));
  if (st == St::Tap) b = uint16_t(b | kLB);
  // The game only acts on a new packet number: give one whenever the buttons it sees differ
  // from the pad, and once more when they stop differing.
  static bool was_changed = false;
  static uint32_t packet = 0x60000000;
  const bool changed = b != uint16_t(state->gamepad.buttons) || injected;
  if (changed || was_changed) state->packet_number = packet++;
  was_changed = changed;
  state->gamepad.buttons = b;
}

REX_EXTERN(__imp__XamInputGetState) {
  uint32_t user = ctx.r3.u32, flags = ctx.r4.u32, state_ptr = ctx.r5.u32;
  if ((flags & 0xFF) && (flags & 1 /*XINPUT_FLAG_GAMEPAD*/) == 0) {
    ctx.r3.u64 = 0x48F;  // X_ERROR_DEVICE_NOT_CONNECTED
    return;
  }
  if ((user & 0xFF) == 0xFF || (flags & 0x40000000 /*XINPUT_FLAG_ANY_USER*/)) user = 0;
  auto* is = static_cast<rex::input::InputSystem*>(REX_KERNEL_STATE()->emulator()->input_system());
  auto* state = state_ptr
                    ? REX_KERNEL_MEMORY()->TranslateVirtual<rex::input::X_INPUT_STATE*>(state_ptr)
                    : nullptr;
  uint32_t result = is->GetState(user, state);

  DumpResolvesOnce();

  if (user == 0 && state) PadInjectAndChord(state, result);

  // Dev menu: publish the real pad, and keep it away from the game while the menu is open.
  if (user == 0 && state) {
    sr2dev::pad_buttons.store(result == 0 ? uint32_t(uint16_t(state->gamepad.buttons)) : 0u,
                              std::memory_order_relaxed);
    sr2dev::pad_lx.store(result == 0 ? int(int16_t(state->gamepad.thumb_lx)) : 0,
                         std::memory_order_relaxed);
    sr2dev::pad_ly.store(result == 0 ? int(int16_t(state->gamepad.thumb_ly)) : 0,
                         std::memory_order_relaxed);
    sr2dev::pad_lt.store(result == 0 ? int(state->gamepad.left_trigger) : 0,
                         std::memory_order_relaxed);
    if (result == 0 && sr2dev::menu_open.load(std::memory_order_relaxed)) {
      static std::atomic<uint32_t> menu_packet{0x40000000};
      std::memset(state, 0, sizeof(*state));
      state->packet_number = menu_packet.fetch_add(1);
    }
  }

  static const bool autoplay = [] {
    const char* v = std::getenv("SR2_AUTOCONTINUE");
    return v && v[0] == '1';
  }();
  if (autoplay && user == 0 && state) {
    using clock = std::chrono::steady_clock;
    static const auto start = clock::now();
    static std::atomic<uint32_t> packet{1};
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - start).count();
    if (result != 0) std::memset(state, 0, sizeof(*state));
    struct Tap { long long at; uint16_t button; };
    static const Tap kTaps[] = {{12000, 0x0010 /*START*/}, {15000, 0x0010}, {18000, 0x1000 /*A*/},
                                {22000, 0x1000}};
    for (const Tap& t : kTaps) {
      if (ms >= t.at && ms < t.at + 200) {
        state->gamepad.buttons = uint16_t(uint16_t(state->gamepad.buttons) | t.button);
      }
    }
    // Test aids: SR2_TEST_WEAPON=n gives weapon n of the table 45 s in; SR2_TEST_FIRE=1 then
    // holds the right trigger from 50 s on.
    static const int test_weapon = [] {
      const char* v = std::getenv("SR2_TEST_WEAPON");
      return v && v[0] ? std::atoi(v) : -1;
    }();
    static const bool test_fire = [] {
      const char* v = std::getenv("SR2_TEST_FIRE");
      return v && v[0] == '1';
    }();
    static bool test_given = false;
    if (test_weapon >= 0 && !test_given && ms >= 45000) {
      test_given = true;
      sr2dev::weapon_request.store(test_weapon);
    }
    if (test_fire && ms >= 50000 && (ms / 1500) % 4 != 3) state->gamepad.right_trigger = 255;
    // The game only acts on a new packet number, so tick it every call.
    state->packet_number = packet.fetch_add(1);
    result = 0;
  }
  ctx.r3.u64 = result;
}
