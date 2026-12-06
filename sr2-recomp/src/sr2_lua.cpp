// Saints Row 2 recomp: live Lua console (docs/STARKILLER_PLAN.md, Phase 0).
//
// Write a chunk to <root>\run\lua_in.txt; it runs on the game thread from the frame timer
// hook, the file is deleted, and the result is appended to <root>\logs\lua_out.txt (and the
// run log). A chunk that starts with '=' is an expression: "=1+1" returns "2".
//   <root> = SR2_LUA_DIR if set, else the project root four levels above sr2.exe.
//   SR2_LUA=0 switches the console off.
//
// Lua 5.0 (not 5.1 as in TFU): no '#' or '%' operators, table.getn, varargs are 'arg'.
//
// Guest functions (disc xex, found 2026-12-05 by tracing lua_pcall, see sr2_manifest.toml):
//   *(0x83785514)  the game's lua_State
//   0x829CCA40     luaL_loadbuffer(L, buf, size, name)
//   0x829C93B0     lua_pcall(L, nargs, nresults, errfunc)
//   0x829C8750     lua_tostring(L, idx) -> char* (TString chars at +16)
//   0x829C8100     lua_settop(L, idx)
// lua_State (Lua 5.0, 16-byte TObject): +8 top, +12 base, +16 global_State, +20 ci,
//   +40 base_ci, +46 nCcalls, +88 errorJmp.
// global_State: +32 GCthreshold, +36 nblocks (sub_829C8C00 collects when nblocks >= threshold).
// Errors unwind through guest setjmp 0x82A8D140 / longjmp 0x82A8CE20 (manifest [entrypoint]);
// without those a Lua error corrupted the host stack.

#include "generated/default/sr2_pch.h"

#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#endif

#include "sr2_guest.h"
#include "sr2_dev.h"
#include "sr2_lua.h"
#include "sr2_dash.h"
#include "sr2_statue.h"
#include "sr2_powers.h"

DECLARE_REX_FUNC(sub_829CCA40);  // luaL_loadbuffer
DECLARE_REX_FUNC(sub_829C93B0);  // lua_pcall
DECLARE_REX_FUNC(sub_829C8750);  // lua_tostring
DECLARE_REX_FUNC(sub_829C8100);  // lua_settop

namespace {

constexpr uint32_t kLuaStatePtr = 0x83785514;

std::mutex g_mu;
std::deque<std::string> g_queue;
std::filesystem::path g_in, g_out;

uint32_t Rd32(const uint8_t* base, uint32_t a) {
  uint32_t v;
  std::memcpy(&v, base + a, 4);
  return __builtin_bswap32(v);
}
uint16_t Rd16(const uint8_t* base, uint32_t a) {
  uint16_t v;
  std::memcpy(&v, base + a, 2);
  return __builtin_bswap16(v);
}
void Wr32(uint8_t* base, uint32_t a, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + a, &v, 4);
}

using sr2guest::Readable;

std::string RdStr(const uint8_t* base, uint32_t a, size_t max = 16000) {
  std::string s;
  for (uint64_t p = a; s.size() < max && p < 0x100000000ull; ++p) {
    if ((p == a || (p & 0xFFF) == 0) && !Readable(base, uint32_t(p), 1)) break;  // once per page
    if (!base[p]) break;
    s.push_back(char(base[p]));
  }
  return s;
}

void Out(const std::string& line) {
  REXLOG_INFO("lua: {}", line);
  std::ofstream(g_out, std::ios::app) << line << "\n";
}

bool Enabled() {
  static const bool on = [] {
    const char* v = std::getenv("SR2_LUA");
    const bool en = !(v && v[0] == '0');
    std::filesystem::path root;
    if (const char* d = std::getenv("SR2_LUA_DIR"); d && *d) {
      root = d;
    } else {
#if defined(_WIN32)
      wchar_t buf[MAX_PATH];
      GetModuleFileNameW(nullptr, buf, MAX_PATH);
      // sr2-recomp\out\build\win-amd64-release\sr2.exe -> project root
      root = std::filesystem::path(buf).parent_path() / ".." / ".." / ".." / "..";
#endif
    }
    std::error_code ec;
    root = std::filesystem::weakly_canonical(root, ec);
    std::filesystem::create_directories(root / "run", ec);
    std::filesystem::create_directories(root / "logs", ec);
    g_in = root / "run" / "lua_in.txt";
    g_out = root / "logs" / "lua_out.txt";
    if (en) {
      REXLOG_INFO("Lua console: on, watching {} -> {} (SR2_LUA=0 turns it off)", g_in.string(), g_out.string());
    } else {
      REXLOG_INFO("Lua console: off (SR2_LUA=0)");
    }
    return en;
  }();
  return on;
}

void PollFile() {
  static auto last = std::chrono::steady_clock::now();
  const auto now = std::chrono::steady_clock::now();
  if (now - last < std::chrono::milliseconds(250)) return;
  last = now;
  std::error_code ec;
  if (!std::filesystem::exists(g_in, ec)) return;
  std::string code;
  {
    std::ifstream f(g_in, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    code = ss.str();
  }
  std::filesystem::remove(g_in, ec);
  while (!code.empty() && (code.back() == '\n' || code.back() == '\r' || code.back() == ' ')) code.pop_back();
  while (!code.empty() && (code.front() == '\n' || code.front() == '\r' || code.front() == ' ')) code.erase(0, 1);
  if (code.empty()) return;
  std::lock_guard lk(g_mu);
  g_queue.push_back(std::move(code));
}

std::string RunChunk(PPCContext& ctx, uint8_t* base, const std::string& src) {
  const uint32_t L = Rd32(base, kLuaStatePtr);
  if (!Readable(base, L, 96)) return fmt::format("not run: lua_State unreadable (*{:08X} = {:08X})", kLuaStatePtr, L);
  const uint32_t G = Rd32(base, L + 16);
  if (!Readable(base, G, 40)) return fmt::format("not run: global_State {:08X} unreadable", G);
  // Not inside a Lua call (the frame timer should run from the main loop; say so if it does not).
  const uint32_t ci = Rd32(base, L + 20), base_ci = Rd32(base, L + 40);
  const uint16_t ncc = Rd16(base, L + 46);
  if (ci != base_ci || ncc != 0)
    return fmt::format("not run: Lua call in progress (ci {:08X} base_ci {:08X} nCcalls {})", ci, base_ci, ncc);

  const bool expr = !src.empty() && src[0] == '=';
  const std::string code = expr ? "return tostring(" + src.substr(1) + ")" : src;
  if (code.size() > 7000) return "error: chunk too long (7000 bytes max)";

  PPCContext c = ctx;
  const uint32_t sp = (ctx.r1.u32 - 0x2000) & ~0xFu;
  const uint32_t buf = sp + 0x100, name = sp + 0x1F00;
  std::memcpy(base + buf, code.c_str(), code.size() + 1);
  std::memcpy(base + name, "=sr2", 5);
  Wr32(base, sp, ctx.r1.u32);  // back chain

  // Stack depth as an index, never an absolute pointer: the stack can be reallocated.
  const int32_t saved_idx = int32_t(Rd32(base, L + 8) - Rd32(base, L + 12)) / 16;
  // No collection while our chunk runs (TFU 2026-11-17: a collection triggered by console
  // allocations freed something the engine still held). The threshold then moves up by what
  // we allocated, so the game's own collection timing is unchanged.
  const uint32_t gc_threshold = Rd32(base, G + 32), gc_n0 = Rd32(base, G + 36);
  Wr32(base, G + 32, 0xFFFFFFF0u);

  c.r1.u64 = sp; c.r3.u64 = L; c.r4.u64 = buf; c.r5.u64 = code.size(); c.r6.u64 = name;
  sub_829CCA40(c, base);
  int st = int(c.r3.u32);
  const bool syntax = st != 0;
  if (st == 0) {
    c.r1.u64 = sp; c.r3.u64 = L; c.r4.u64 = 0; c.r5.u64 = 1; c.r6.u64 = 0;
    sub_829C93B0(c, base);
    st = int(c.r3.u32);
  }
  c.r1.u64 = sp; c.r3.u64 = L; c.r4.u64 = 0xFFFFFFFFu;
  sub_829C8750(c, base);
  const std::string s = RdStr(base, c.r3.u32);
  std::string res;
  if (st == 0) {
    res = s.empty() && !expr ? std::string("ok") : s;
  } else {
    res = fmt::format("error ({} {}): {}", syntax ? "load" : "run", st, s.empty() ? std::string("(no message)") : s);
  }

  c.r1.u64 = sp; c.r3.u64 = L; c.r4.u64 = uint32_t(saved_idx);
  sub_829C8100(c, base);
  const uint32_t gc_n1 = Rd32(base, G + 36);
  const uint64_t t = uint64_t(gc_threshold) + (gc_n1 > gc_n0 ? gc_n1 - gc_n0 : 0);
  Wr32(base, G + 32, t > 0xFFFFFFF0ull ? 0xFFFFFFF0u : uint32_t(t));

  const int32_t after_idx = int32_t(Rd32(base, L + 8) - Rd32(base, L + 12)) / 16;
  if (after_idx != saved_idx) res += fmt::format("  [stack {} -> {}]", saved_idx, after_idx);
  return res;
}

}  // namespace

namespace sr2lua {

std::string Run(PPCContext& ctx, uint8_t* base, const std::string& code) {
  return RunChunk(ctx, base, code);
}

void Queue(const std::string& code) {
  if (!Enabled() || code.empty()) return;
  std::lock_guard lk(g_mu);
  g_queue.push_back(code);
}

void Tick(PPCContext& ctx, uint8_t* base) {
  if (!Enabled()) return;
  PollFile();
  std::string code;
  {
    std::lock_guard lk(g_mu);
    if (g_queue.empty()) return;
    code = std::move(g_queue.front());
    g_queue.pop_front();
  }
  const auto t0 = std::chrono::steady_clock::now();
  std::string res;
  // Native commands (not Lua): "@push" fires a Force Push next frame (result in the run log);
  // "@veh <id> [variant]" asks for vehicle <id> in front of the player, as the dev menu does.
  if (code.rfind("@pushasleep", 0) == 0) {
    const uint32_t h = sr2powers::last_spawned.load();
    sr2powers::push_when_asleep.store(h);
    res = h ? fmt::format("will push {:08X} as soon as its island sleeps", h) : "no vehicle spawned yet (@veh first)";
  } else if (code.rfind("@pushlast", 0) == 0) {
    // test: push only the vehicle the dev menu spawned last, wherever it is
    const uint32_t h = sr2powers::last_spawned.load();
    if (h) {
      sr2powers::push_only.store(h);
      sr2powers::push_request.store(true);
      res = fmt::format("push requested for handle {:08X} only", h);
    } else {
      res = "no vehicle spawned yet (@veh first)";
    }
  } else if (code.rfind("@push", 0) == 0) {
    sr2powers::push_request.store(true);
    res = "push requested (see the run log for 'Force push')";
  } else if (code.rfind("@set ", 0) == 0) {
    // "@set <strength|lift|range|cone|spin> <value>": Force Push tuning
    char key[32] = {};
    float val = 0.0f;
    if (std::sscanf(code.c_str() + 5, "%31s %f", key, &val) == 2) {
      const std::string k = key;
      std::atomic<float>* p = k == "strength" ? &sr2powers::push_strength
                            : k == "lift"     ? &sr2powers::push_lift
                            : k == "range"    ? &sr2powers::push_range
                            : k == "cone"     ? &sr2powers::push_cone
                            : k == "spin"     ? &sr2powers::push_spin
                                              : nullptr;
      if (p) {
        p->store(val);
        res = fmt::format("push {} = {}", k, val);
      } else {
        res = "unknown setting (strength, lift, range, cone, spin)";
      }
    } else {
      res = "usage: @set <strength|lift|range|cone|spin> <value>";
    }
  } else if (code.rfind("@warp ", 0) == 0) {
    float x = 0, y = 0, z = 0;
    res = std::sscanf(code.c_str() + 6, "%f %f %f", &x, &y, &z) == 3 ? sr2dash::WarpTo(ctx, base, x, y, z) : "usage: @warp x y z";
  } else if (code.rfind("@mem ", 0) == 0) {
    // research aid: "@mem <hex addr> [words] [*]": dump words as hex and float (big-endian);
    // with "*", first follow the pointer stored at addr.
    unsigned a = 0, n = 32;
    const bool deref = code.find('*') != std::string::npos;
    std::sscanf(code.c_str() + 5, "%x %u", &a, &n);
    if (n > 512) n = 512;
    if (deref && Readable(base, a, 4)) a = Rd32(base, a);
    if (!Readable(base, a, n * 4)) {
      res = fmt::format("{:08X}: not readable", a);
    } else {
      res = fmt::format("{:08X}:", a);
      for (unsigned i = 0; i < n; ++i) {
        const uint32_t w = Rd32(base, a + i * 4);
        float f;
        std::memcpy(&f, &w, 4);
        if (i % 4 == 0) res += fmt::format("\n  +{:03X}", i * 4);
        res += (std::fabs(f) > 1e-4f && std::fabs(f) < 1e6f) ? fmt::format("  {:08X} {:>10.4f}", w, f) : fmt::format("  {:08X} {:>10}", w, "");
      }
    }
  } else if (code.rfind("@statue", 0) == 0) {
    // "@statue mode <0|1|2>" (0 in the frame with depth, 1 overlay, 2 both), "@statue on|off"
    int m = -1;
    float ox, oy, oz;
    if (std::sscanf(code.c_str() + 7, " offset %f %f %f", &ox, &oy, &oz) == 3) {
      sr2statue::offset_x.store(ox);
      sr2statue::offset_y.store(oy);
      sr2statue::offset_z.store(oz);
    }
    if (std::sscanf(code.c_str() + 7, " mode %d", &m) == 1) sr2statue::draw_mode.store(((m % 3) + 3) % 3);
    if (code == "@statue on") sr2statue::enabled.store(true);
    if (code == "@statue off") sr2statue::enabled.store(false);
    res = fmt::format("statue {}, mode {}, offset ({:.1f}, {:.1f}, {:.1f})", sr2statue::enabled.load() ? "on" : "off",
                      sr2statue::draw_mode.load(), sr2statue::offset_x.load(), sr2statue::offset_y.load(), sr2statue::offset_z.load());
  } else if (code.rfind("@cam", 0) == 0) {
    // research aid: "@cam [copy 0-2] [v|h|4]": which camera copy the statue uses, FOV horizontal/vertical
    int c = sr2statue::cam_copy.load();
    char m = "vh4"[sr2statue::fov_mode.load() % 3];
    std::sscanf(code.c_str() + 4, "%d %c", &c, &m);
    sr2statue::cam_copy.store(c % 3);
    sr2statue::fov_mode.store(m == 'v' ? 0 : m == 'h' ? 1 : 2);
    res = fmt::format("statue camera copy {}, fov {}", c % 3, m == 'v' ? "vertical" : m == 'h' ? "horizontal" : "horizontal at 4:3");
  } else if (code.rfind("@anim", 0) == 0) {
    // "@anim push|dash|dashend [name]": set ("-" = none) or show the power animations
    char which[16] = {};
    int used = 0;
    if (std::sscanf(code.c_str() + 5, " %15s %n", which, &used) >= 1) {
      const std::string w = which;
      const auto a = w == "push" ? sr2powers::Anim::Push : w == "dash" ? sr2powers::Anim::Dash : sr2powers::Anim::DashEnd;
      if (w != "push" && w != "dash" && w != "dashend") {
        res = "usage: @anim push|dash|dashend [name]";
      } else {
        std::string name = used ? code.substr(5 + used) : "";
        while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
        if (name == "-") name.clear();
        if (used && 5 + used < int(code.size())) sr2powers::SetAnimName(a, name);
        res = fmt::format("{} animation: \"{}\"", w, sr2powers::AnimName(a));
      }
    } else {
      res = fmt::format("push \"{}\", dash \"{}\", dashend \"{}\"", sr2powers::AnimName(sr2powers::Anim::Push),
                        sr2powers::AnimName(sr2powers::Anim::Dash), sr2powers::AnimName(sr2powers::Anim::DashEnd));
    }
  } else if (code.rfind("@dash", 0) == 0) {
    // "@dash [metres] [ms]": one Force Dash along the player's facing (same as hold LB + tap A)
    float d = sr2dash::distance.load(), ms = sr2dash::duration_ms.load();
    std::sscanf(code.c_str() + 5, "%f %f", &d, &ms);
    sr2dash::distance.store(d);
    sr2dash::duration_ms.store(ms);
    sr2dash::request.store(true);
    res = fmt::format("dash {:.1f} m in {:.0f} ms requested", d, ms);
  } else if (code.rfind("@dumpdeep", 0) == 0) {
    std::string tag = code.size() > 10 ? code.substr(10) : "x";
    for (char& c : tag) if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
    res = sr2powers::DumpDeep(base, (g_out.parent_path() / ("deep_" + tag + ".bin")).string());
  } else if (code.rfind("@probe", 0) == 0) {
    res = sr2powers::ProbePlayer(base);
  } else if (code.rfind("@pad ", 0) == 0) {
    // "@pad <buttons hex> <ms> [lx ly]": OR these buttons into the pad for ms (XINPUT bits: LB 0100,
    // X 4000, A 1000) and optionally hold the sticks (-32768..32767): "@pad b ms [lx ly [rx ry]]"
    unsigned b = 0;
    int ms = 0, lx = 0, ly = 0, rx = 0, ry = 0;
    static const bool allowed = [] {
      const char* v = std::getenv("SR2_TEST_PAD");
      return v && v[0] == '1';
    }();
    if (!allowed) {
      res = "pad injection is off (start the game with SR2_TEST_PAD=1)";
    } else if (std::sscanf(code.c_str() + 5, "%x %d %d %d %d %d", &b, &ms, &lx, &ly, &rx, &ry) >= 2) {
      const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now().time_since_epoch()).count();
      sr2powers::pad_inject.store(b & 0xFFFF);
      sr2powers::pad_inject_lx.store(lx);
      sr2powers::pad_inject_ly.store(ly);
      sr2powers::pad_inject_rx.store(rx);
      sr2powers::pad_inject_ry.store(ry);
      sr2powers::pad_inject_until.store(now + ms);
      res = fmt::format("pad {:04X} sticks ({}, {}) ({}, {}) for {} ms", b & 0xFFFF, lx, ly, rx, ry, ms);
    } else {
      res = "usage: @pad <buttons hex> <ms>";
    }
  } else if (code.rfind("@wake", 0) == 0) {
    sr2powers::push_wake.store(code.find('0') == std::string::npos);
    res = fmt::format("push wakes sleeping bodies: {}", sr2powers::push_wake.load() ? "on" : "off");
  } else if (code.rfind("@veh", 0) == 0) {
    int id = -1, variant = 0;
    if (std::sscanf(code.c_str() + 4, "%d %d", &id, &variant) < 1) {
      // "@veh <name part>": first vehicle whose internal name (info entry +0x80) contains it
      std::string want = code.substr(4);
      while (!want.empty() && want.front() == ' ') want.erase(0, 1);
      const uint32_t count = Rd32(base, sr2dev::kVehicleCount);
      for (uint32_t i = 0; !want.empty() && i < count && i < sr2dev::kVehicleMax; ++i) {
        if (RdStr(base, sr2dev::kVehicleInfo + i * sr2dev::kVehicleInfoSize + 0x80, 64).find(want) != std::string::npos) {
          id = int(i);
          break;
        }
      }
    }
    if (id >= 0) {
      sr2dev::vehicle_request.store(id | ((variant + 1) << 16));
      res = fmt::format("vehicle {} variant {} requested", id, variant);
    } else {
      res = "usage: @veh <id> [variant]";
    }
  } else {
    res = RunChunk(ctx, base, code);
  }
  const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
  std::string first = code.substr(0, code.find('\n'));
  if (first.size() > 120) first = first.substr(0, 120) + "...";
  Out(fmt::format("> {}", first));
  Out(fmt::format("< {}  ({} us)", res, us));
}

}  // namespace sr2lua
