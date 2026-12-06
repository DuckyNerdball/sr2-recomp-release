// sr2 - ReXGlue Recompiled Project
//
// Customize your app by overriding virtual hooks from rex::ReXApp.

#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/graphics/command_processor.h>
#include <rex/graphics/graphics_system.h>
#include <rex/logging.h>
#include <rex/rex_app.h>
#include <rex/runtime.h>
#include <rex/system/xmemory.h>
#include <rex/ui/imgui_dialog.h>

#include <string>
#include <utility>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "sr2_dev.h"
#include "sr2_dash.h"
#include "sr2_powers.h"
#include "sr2_statue.h"

// Small always-on frame rate readout at the top centre of the window. SR2_FPS=0 in the
// environment turns it off.
// The GPU command processor's counter goes up once per game frame (swap) AND once per
// guest vertical blank, so the vblank rate is subtracted to leave the game's frame rate.
// (First version showed the raw counter: 240 on a 120 fps title screen at 120 Hz.)
class Sr2FpsDialog : public rex::ui::ImGuiDialog {
 public:
  Sr2FpsDialog(rex::ui::ImGuiDrawer* drawer, std::function<uint32_t()> frame_counter,
               std::function<double()> vblank_rate)
      : rex::ui::ImGuiDialog(drawer),
        frame_counter_(std::move(frame_counter)),
        vblank_rate_(std::move(vblank_rate)) {}

 protected:
  void OnDraw(ImGuiIO& io) override {
    const auto now = std::chrono::steady_clock::now();
    const double dt = std::chrono::duration<double>(now - last_time_).count();
    if (dt >= 0.5) {
      const uint32_t frames = frame_counter_ ? frame_counter_() : 0;
      const double raw = double(uint32_t(frames - last_frames_)) / dt;
      const double fps = raw - (vblank_rate_ ? vblank_rate_() : 60.0);
      fps_ = fps > 0.0 ? fps : 0.0;
      last_frames_ = frames;
      last_time_ = now;
      // SR2_FPS_LOG=1: one log line every 5 s, for benchmark scripts (Bench-SR2.ps1).
      static const bool log_fps = [] {
        const char* v = std::getenv("SR2_FPS_LOG");
        return v && v[0] == '1';
      }();
      if (log_fps) {
        log_sum_ += fps_;
        if (++log_n_ >= 10) {
          REXLOG_INFO("SR2 FPS avg {:.1f}", log_sum_ / log_n_);
          log_sum_ = 0.0;
          log_n_ = 0;
        }
      }
    }
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, 6.0f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.35f);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##sr2fps", nullptr, flags)) {
      ImGui::Text("%.0f FPS", fps_);
    }
    ImGui::End();
  }

 private:
  std::function<uint32_t()> frame_counter_;
  std::function<double()> vblank_rate_;
  std::chrono::steady_clock::time_point last_time_ = std::chrono::steady_clock::now();
  uint32_t last_frames_ = 0;
  double fps_ = 0.0;
  double log_sum_ = 0.0;
  int log_n_ = 0;
};

// Controls hint for the Force powers, bottom left, only on foot with a chord available.
// SR2_CONTROLS_HINT=0 starts it hidden; the Powers tab of the dev menu toggles it.
class Sr2ControlsDialog : public rex::ui::ImGuiDialog {
 public:
  explicit Sr2ControlsDialog(rex::ui::ImGuiDrawer* drawer) : rex::ui::ImGuiDialog(drawer) {
    if (const char* v = std::getenv("SR2_CONTROLS_HINT"); v && v[0] == '0') {
      sr2powers::show_controls.store(false);
      REXLOG_INFO("Controls hint: hidden at start (SR2_CONTROLS_HINT=0)");
    }
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    using namespace sr2powers;
    if (!show_controls.load() || !on_foot.load() || !chord_enabled.load()) return;
    const bool push = enabled.load(), dash = sr2dash::enabled.load();
    if (!push && !dash) return;
    ImGui::SetNextWindowPos(ImVec2(16.0f, io.DisplaySize.y * 0.40f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.30f);
    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
        ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("##sr2controls", nullptr, flags)) {
      ImGui::TextColored(ImVec4(0.55f, 0.8f, 1.0f, 1.0f), "Force  (hold LB)");
      if (push) ImGui::TextUnformatted("  LB + X   Push");
      if (dash) ImGui::TextUnformatted("  LB + A   Dash");
      ImGui::TextDisabled("  F2 / L3+R3: Powers tab");
    }
    ImGui::End();
  }
};

// Statue v0 (docs/STARKILLER_MVP.md Track B step 4): a 1.8 m box at the player's feet and facing,
// projected with the game camera captured on the game thread (sr2_statue.cpp) and drawn on top of
// the finished frame, no depth. Front face red, an arrow on the ground along the player's forward.
class Sr2StatueDialog : public rex::ui::ImGuiDialog {
 public:
  Sr2StatueDialog(rex::ui::ImGuiDrawer* drawer, std::function<rex::graphics::CommandProcessor*()> cp)
      : rex::ui::ImGuiDialog(drawer), cp_(std::move(cp)) {
    if (const char* v = std::getenv("SR2_STATUE_MODE"); v && *v) sr2statue::draw_mode.store(std::atoi(v) % 3);
  }

 protected:
  // v1: the placeholder box (1.8 m, front face red, a yellow arrow on the ground along forward),
  // drawn by the GPU backend inside the game's frame (host_overlay.h in the SDK).
  static std::shared_ptr<const rex::graphics::HostOverlayMesh> BoxMesh() {
    auto m = std::make_shared<rex::graphics::HostOverlayMesh>();
    constexpr float hx = 0.30f, hz = 0.18f, h = 1.8f;
    auto quad = [&](const float* a, const float* b, const float* c, const float* d, const float* n, const float* col) {
      const float* v[6] = {a, b, c, a, c, d};
      for (const float* p : v) {
        m->vertices.insert(m->vertices.end(), {p[0], p[1], p[2], n[0], n[1], n[2]});
      }
      for (int t = 0; t < 2; ++t) m->triangle_colors.insert(m->triangle_colors.end(), col, col + 4);
    };
    const float p[8][3] = {{-hx, 0, -hz}, {hx, 0, -hz}, {hx, 0, hz}, {-hx, 0, hz},
                           {-hx, h, -hz}, {hx, h, -hz}, {hx, h, hz}, {-hx, h, hz}};
    const float red[4] = {0.9f, 0.12f, 0.1f, 1}, blue[4] = {0.25f, 0.6f, 0.95f, 1}, top[4] = {0.9f, 0.9f, 0.9f, 1},
                yellow[4] = {1.0f, 0.85f, 0.0f, 1};
    const float nf[3] = {0, 0, 1}, nb[3] = {0, 0, -1}, nl[3] = {-1, 0, 0}, nr[3] = {1, 0, 0}, nu[3] = {0, 1, 0},
                nd[3] = {0, -1, 0};
    quad(p[3], p[2], p[6], p[7], nf, red);
    quad(p[1], p[0], p[4], p[5], nb, blue);
    quad(p[0], p[3], p[7], p[4], nl, blue);
    quad(p[2], p[1], p[5], p[6], nr, blue);
    quad(p[4], p[7], p[6], p[5], nu, top);
    quad(p[0], p[1], p[2], p[3], nd, blue);
    // Arrow on the ground in front: a thin flat triangle from the box to 1 m ahead.
    const float a0[3] = {-0.12f, 0.03f, hz}, a1[3] = {0.12f, 0.03f, hz}, a2[3] = {0.0f, 0.03f, 1.0f};
    for (const float* q : {a0, a1, a2}) m->vertices.insert(m->vertices.end(), {q[0], q[1], q[2], 0, 1, 0});
    m->triangle_colors.insert(m->triangle_colors.end(), yellow, yellow + 4);
    return m;
  }

  void PushFrame(const sr2statue::Snapshot& s) {
    rex::graphics::CommandProcessor* cp = cp_ ? cp_() : nullptr;
    if (!cp) return;
    auto& ov = cp->host_overlay();
    if (!mesh_sent_) {
      ov.SetMesh(BoxMesh());
      mesh_sent_ = true;
    }
    rex::graphics::HostOverlayFrame f;
    const int mode = sr2statue::draw_mode.load();
    f.enabled = s.valid && sr2statue::enabled.load() && (mode == 0 || mode == 2);
    const float off[3] = {sr2statue::offset_x.load(), sr2statue::offset_y.load(), sr2statue::offset_z.load()};
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) f.world[r][c] = s.rows[r][c];
      f.world[3][r] = s.pos[r] + off[0] * s.rows[0][r] + off[1] * s.rows[1][r] + off[2] * s.rows[2][r];
      f.cam_pos[r] = s.cam_pos[r];
      f.cam_forward[r] = s.cam_rows[2][r];
    }
    f.world[3][3] = 1.0f;
    const float l[3] = {0.3f, -1.0f, 0.2f};
    const float ll = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
    for (int r = 0; r < 3; ++r) f.light_dir[r] = l[r] / ll;
    f.frame = s.frame;
    ov.SetFrame(f);
  }

  void OnDraw(ImGuiIO& io) override {
    const sr2statue::Snapshot s = sr2statue::Latest();
    PushFrame(s);
    if (sr2statue::draw_mode.load() == 0) return;
    if (!s.valid || !sr2statue::enabled.load()) return;
    const float W = io.DisplaySize.x, H = io.DisplaySize.y;
    if (W < 16.0f || H < 16.0f) return;
    const float half = s.fov_deg * 0.5f * 3.14159265f / 180.0f;
    float tx, ty;
    const int mode = sr2statue::fov_mode.load();
    if (mode == 0) {
      ty = std::tan(half);
    } else if (mode == 1) {
      ty = std::tan(half) * H / W;
    } else {
      ty = std::tan(half) * 0.75f;
    }
    tx = ty * W / H;
    // Local box corner (x right, y up, z forward) -> world -> screen; false if behind the camera.
    auto project = [&](float lx, float ly, float lz, ImVec2& out, float& depth) {
      float w[3];
      for (int i = 0; i < 3; ++i) w[i] = s.pos[i] + lx * s.rows[0][i] + ly * s.rows[1][i] + lz * s.rows[2][i];
      float d[3] = {w[0] - s.cam_pos[0], w[1] - s.cam_pos[1], w[2] - s.cam_pos[2]};
      const float x = d[0] * s.cam_rows[0][0] + d[1] * s.cam_rows[0][1] + d[2] * s.cam_rows[0][2];
      const float y = d[0] * s.cam_rows[1][0] + d[1] * s.cam_rows[1][1] + d[2] * s.cam_rows[1][2];
      const float z = d[0] * s.cam_rows[2][0] + d[1] * s.cam_rows[2][1] + d[2] * s.cam_rows[2][2];
      depth = z;
      if (z < 0.1f) return false;
      out = ImVec2(W * 0.5f * (1.0f + x / (z * tx)), H * 0.5f * (1.0f - y / (z * ty)));
      return true;
    };
    constexpr float hx = 0.30f, hz = 0.18f, h = 1.8f;
    const float cx[8] = {-hx, hx, hx, -hx, -hx, hx, hx, -hx};
    const float cy[8] = {0, 0, 0, 0, h, h, h, h};
    const float cz[8] = {-hz, -hz, hz, hz, -hz, -hz, hz, hz};
    ImVec2 p[8];
    float z[8];
    for (int i = 0; i < 8; ++i) {
      if (!project(cx[i], cy[i], cz[i], p[i], z[i])) return;
    }
    struct Face { int v[4]; ImU32 fill; float depth; };
    Face faces[6] = {
        {{3, 2, 6, 7}, IM_COL32(230, 40, 40, 170), 0},   // front (+z)
        {{0, 1, 5, 4}, IM_COL32(40, 160, 230, 110), 0},  // back
        {{0, 3, 7, 4}, IM_COL32(40, 160, 230, 110), 0},  // left
        {{1, 2, 6, 5}, IM_COL32(40, 160, 230, 110), 0},  // right
        {{4, 5, 6, 7}, IM_COL32(40, 160, 230, 110), 0},  // top
        {{0, 1, 2, 3}, IM_COL32(40, 160, 230, 110), 0},  // bottom
    };
    for (Face& f : faces) f.depth = (z[f.v[0]] + z[f.v[1]] + z[f.v[2]] + z[f.v[3]]) * 0.25f;
    std::sort(std::begin(faces), std::end(faces), [](const Face& a, const Face& b) { return a.depth > b.depth; });
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    for (const Face& f : faces) {
      dl->AddQuadFilled(p[f.v[0]], p[f.v[1]], p[f.v[2]], p[f.v[3]], f.fill);
      dl->AddQuad(p[f.v[0]], p[f.v[1]], p[f.v[2]], p[f.v[3]], IM_COL32(255, 255, 255, 220), 1.5f);
    }
    ImVec2 a0, a1, al, ar;
    float dz;
    if (project(0, 0.02f, 0, a0, dz) && project(0, 0.02f, 1.0f, a1, dz) && project(-0.15f, 0.02f, 0.8f, al, dz) &&
        project(0.15f, 0.02f, 0.8f, ar, dz)) {
      dl->AddLine(a0, a1, IM_COL32(255, 230, 0, 255), 3.0f);
      dl->AddTriangleFilled(a1, al, ar, IM_COL32(255, 230, 0, 255));
    }
  }
 private:
  std::function<rex::graphics::CommandProcessor*()> cp_;
  bool mesh_sent_ = false;
};

// Dev / cheat menu: F2, or click both sticks (L3 + R3). Lists the game's own cheats (every
// entry of cheats.xtbl, unlocked on the phone or not) and asks the game thread to fire the
// selected one. Pad: D-pad up/down, LB/RB page, A activate, B close. Keyboard: Up/Down,
// PageUp/PageDown, Enter. Mouse works too when the game is not holding it.
// Using a cheat marks the save as "cheats used" exactly as dialing it on the phone would.
class Sr2DevMenuDialog : public rex::ui::ImGuiDialog {
 public:
  // aa(-1) returns the current anti-aliasing mode (0 none, 1 FXAA, 2 FXAA extreme); aa(n)
  // sets it. It goes to the command processor, which applies it on its own thread.
  Sr2DevMenuDialog(rex::ui::ImGuiDrawer* drawer, std::function<uint8_t*()> membase,
                   std::function<int(int)> aa)
      : rex::ui::ImGuiDialog(drawer), membase_(std::move(membase)), aa_(std::move(aa)) {}

 protected:
#if defined(_WIN32)
  static bool Readable(const uint8_t* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize >= p + n;
  }
  static bool Pressed(int vk, bool& was) {
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool hit = down && !was;
    was = down;
    return hit;
  }
#else
  static bool Readable(const uint8_t*, size_t) { return false; }
  static bool Pressed(int, bool&) { return false; }
#endif
  static uint32_t Rd32(const uint8_t* base, uint32_t a) {
    uint32_t v;
    std::memcpy(&v, base + a, 4);
    return __builtin_bswap32(v);
  }
  static bool Printable(const uint8_t* p, size_t max, std::string& out, size_t min_len = 4) {
    size_t n = 0;
    while (n < max && p[n] >= 0x20 && p[n] < 0x7F) ++n;
    if (n < min_len || n >= max || p[n] != 0) return false;
    out.assign(reinterpret_cast<const char*>(p), n);
    return true;
  }
  static bool GuestPtr(uint32_t p) { return p >= 0x40000000u && p < 0xF0000000u; }
  // Big-endian UTF-16 (the game's localized display strings), ASCII range only.
  static std::string Utf16(const uint8_t* base, uint32_t p) {
    std::string s;
    if (!GuestPtr(p) || !Readable(base + p, 128)) return s;
    for (uint32_t i = 0; i < 63; ++i) {
      const uint32_t c = (uint32_t(base[p + 2 * i]) << 8) | base[p + 2 * i + 1];
      if (!c) return s.size() >= 3 ? s : std::string();
      if (c < 0x20 || c > 0x24F) return std::string();
      s += c < 0x7F ? char(c) : '?';
    }
    return std::string();
  }
  // "GIVE_WEAPON_DESC" -> "Give weapon"
  static std::string Tidy(std::string s) {
    if (s.size() > 5 && s.compare(s.size() - 5, 5, "_DESC") == 0) s.resize(s.size() - 5);
    for (size_t i = 0; i < s.size(); ++i) {
      if (s[i] == '_') s[i] = ' ';
      else if (i > 0 && s[i] >= 'A' && s[i] <= 'Z') s[i] = char(s[i] + 32);
    }
    return s;
  }
  // Cheat entry (0x68 bytes, mapped from a dump 2026-11-30): +0x0C display name (UTF-16),
  // +0x10 phone number, +0x14 description tag (inline text), +0x54 / +0x58 on / off
  // functions, +0x5C category, +0x60 parameter (weapon or vehicle name), +0x64 amount.
  static std::string EntryName(const uint8_t* base, uint32_t entry) {
    if (!Readable(base + entry, sr2dev::kCheatEntrySize)) return std::string();
    std::string name = Utf16(base, Rd32(base, entry + 0x0C));
    if (name.empty()) {
      std::string tag;
      if (Printable(base + entry + 0x14, 0x40, tag, 3)) name = Tidy(tag);
    }
    std::string extra;
    const uint32_t param = Rd32(base, entry + 0x60);
    if (GuestPtr(param) && Readable(base + param, 64) && Printable(base + param, 64, extra, 2)) {
      name += name.empty() ? extra : ": " + extra;
    }
    const uint32_t phone = Rd32(base, entry + 0x10);
    if (GuestPtr(phone) && Readable(base + phone, 32) && Printable(base + phone, 32, extra, 2)) {
      name += "   " + extra;
    }
    return name;
  }
  void Refresh(const uint8_t* base) {
    names_.clear();
    entries_.clear();
    if (!Readable(base + sr2dev::kCheatCount, 4)) return;
    uint32_t count = Rd32(base, sr2dev::kCheatCount);
    if (count > sr2dev::kCheatMax) count = 0;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t e = sr2dev::kCheatList + sr2dev::kCheatEntrySize * i;
      entries_.push_back(Readable(base + e, 0x80) ? e : 0);
      std::string n = entries_.back() ? EntryName(base, e) : std::string();
      names_.push_back(n.empty() ? "cheat " + std::to_string(i) : n);
    }
    if (!dumped_ && !entries_.empty()) {
      dumped_ = true;  // once, for mapping the entry layout from the log
      for (uint32_t i = 0; i < entries_.size() && i < 4; ++i) {
        if (!entries_[i]) continue;
        std::string hex;
        char b[4];
        for (uint32_t o = 0; o < sr2dev::kCheatEntrySize; ++o) {
          std::snprintf(b, sizeof(b), "%02X", base[entries_[i] + o]);
          hex += b;
          if ((o & 3) == 3) hex += ' ';
        }
        REXLOG_INFO("Dev menu: cheat entry {} at {:08X}: {}", i, entries_[i], hex);
      }
    }
  }

  // Vehicle info entry: internal name inline at +0x80 (e.g. "car_2dr_muscle01"), its hash
  // at +0x98 (confirmed from a dump, 2026-11-30).
  static std::string VehicleName(const uint8_t* base, uint32_t e) {
    std::string s;
    if (!Readable(base + e, 0x100)) return s;
    Printable(base + e + 0x80, 0x18, s, 2);
    return s;
  }
  // The part before the first underscore says what kind of thing it is.
  static std::string VehicleKind(const std::string& internal) {
    const std::string p = internal.substr(0, internal.find('_'));
    if (p == "car") return "1 Car";
    if (p == "truck" || p == "suv" || p == "van" || p == "bus") return "2 Truck / SUV / van";
    if (p == "bike" || p == "motorcycle") return "3 Bike";
    if (p == "heli" || p == "helicopter") return "4 Helicopter";
    if (p == "plane" || p == "airplane" || p == "jet") return "5 Plane";
    if (p == "boat" || p == "jetski" || p == "ship") return "6 Boat";
    if (p == "sp") return "7 Special";
    return "8 Other (" + p + ")";
  }
  void RefreshVehicles(const uint8_t* base) {
    vehicles_.clear();
    vehicle_codes_.clear();
    if (!Readable(base + sr2dev::kVehicleCount, 4)) return;
    const uint32_t count = Rd32(base, sr2dev::kVehicleCount);
    if (count == 0 || count > sr2dev::kVehicleMax) return;
    const uint32_t variants = Readable(base + sr2dev::kVehicleVariants, 4)
                                  ? Rd32(base, sr2dev::kVehicleVariants) : 0;

    // Street names, from the game's own cheats: a vehicle cheat's entry holds the vehicle id
    // at +0x60 and is called "Give <name>".
    std::vector<std::string> street(count);
    for (size_t k = 0; k < entries_.size(); ++k) {
      const uint32_t ce = entries_[k];
      if (!ce || Rd32(base, ce + 0x54) != 0x82393CF0u) continue;
      const uint32_t id = Rd32(base, ce + 0x60);
      if (id >= count) continue;
      std::string n = Utf16(base, Rd32(base, ce + 0x0C));
      if (n.compare(0, 5, "Give ") == 0) n.erase(0, 5);
      if (!n.empty() && street[id].empty()) street[id] = n;
    }

    struct Row { std::string kind, sort, label; uint32_t id, nvar; };
    std::vector<Row> rows;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t e = sr2dev::kVehicleInfo + sr2dev::kVehicleInfoSize * i;
      std::string internal = VehicleName(base, e);
      if (internal.empty()) internal = "vehicle_" + std::to_string(i);
      uint32_t nvar = 0;
      if (GuestPtr(variants) && Readable(base + variants + 12 * i, 12)) {
        nvar = Rd32(base, variants + 12 * i + 8);
        if (nvar > 32) nvar = 0;
      }
      // No cheat for this one: its preview image is named after it ("Attrazione.tga" at
      // +0x260 of the info entry), so take the street name from there.
      if (street[i].empty()) {
        std::string img;
        if (Printable(base + e + 0x260, 0x40, img, 3)) {
          const size_t dot = img.rfind('.');
          if (dot != std::string::npos && dot > 0) img.resize(dot);
          for (char& ch : img) {
            if (ch == '_') ch = ' ';
          }
          if (img != internal) street[i] = img;
        }
      }
      Row r;
      r.kind = VehicleKind(internal);
      r.label = street[i].empty() ? internal : street[i] + "   (" + internal + ")";
      r.sort = street[i].empty() ? "~" + internal : street[i];
      r.id = i;
      r.nvar = nvar;
      rows.push_back(r);
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
      return a.kind != b.kind ? a.kind < b.kind : a.sort < b.sort;
    });
    std::string last_kind;
    for (const Row& r : rows) {
      if (r.kind != last_kind) {
        last_kind = r.kind;
        vehicles_.push_back("===== " + r.kind.substr(2) + " =====");
        vehicle_codes_.push_back(-1);  // header, not selectable
      }
      vehicles_.push_back(r.label);
      vehicle_codes_.push_back(int(r.id));
      for (uint32_t v = 0; v < r.nvar; ++v) {
        vehicles_.push_back("      variant " + std::to_string(v + 1) + "  of " + r.label);
        vehicle_codes_.push_back(int(r.id | ((v + 1) << 16)));
      }
    }
    if (!vehicles_dumped_) {
      vehicles_dumped_ = true;
      REXLOG_INFO("Dev menu: {} vehicles, {} list rows", count, vehicles_.size());
      // Once: every readable string inside one entry, to find the display-name field.
      const uint32_t e = sr2dev::kVehicleInfo + sr2dev::kVehicleInfoSize;
      if (count > 1 && Readable(base + e, sr2dev::kVehicleInfoSize)) {
        std::string found;
        for (uint32_t o = 0; o < sr2dev::kVehicleInfoSize - 4; o += 4) {
          std::string t;
          const uint32_t p = Rd32(base, e + o);
          if (GuestPtr(p) && Readable(base + p, 64) && Printable(base + p, 64, t, 4)) {
            found += " +" + std::to_string(o) + "->" + t;
          } else if ((o & 3) == 0 && Printable(base + e + o, 48, t, 5)) {
            found += " +" + std::to_string(o) + "=" + t;
            o += uint32_t(t.size()) & ~3u;
          }
          if (found.size() > 900) break;
        }
        REXLOG_INFO("Dev menu: vehicle info 1 strings:{}", found);
      }
    }
  }
  // Weapon table (see sr2_dev.h): every entry of weapons.xtbl by internal name. Entries
  // named like a vehicle are that vehicle's mounted gun; they are listed last.
  void RefreshWeapons(const uint8_t* base) {
    weapons_.clear();
    weapon_ids_.clear();
    if (!Readable(base + sr2dev::kWeaponTablePtr, 8)) return;
    const uint32_t table = Rd32(base, sr2dev::kWeaponTablePtr);
    const uint32_t count = Rd32(base, sr2dev::kWeaponCount);
    if (!GuestPtr(table) || count == 0 || count > sr2dev::kWeaponMax) return;
    std::vector<std::pair<std::string, int>> hand, mounted;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t e = table + sr2dev::kWeaponSize * i;
      if (!Readable(base + e, 4)) continue;
      const uint32_t np = Rd32(base, e);
      std::string name;
      if (!GuestPtr(np) || !Readable(base + np, 64) || !Printable(base + np, 64, name, 2)) {
        name = "weapon " + std::to_string(i);
      }
      const std::string p = name.substr(0, name.find('_'));
      const bool veh = p == "car" || p == "truck" || p == "suv" || p == "plane" || p == "heli" ||
                       p == "boat" || p == "bike" || p == "sp";
      (veh ? mounted : hand).emplace_back(name, int(i));
    }
    weapons_.push_back("===== Weapons and items =====");
    weapon_ids_.push_back(-1);
    for (auto& w : hand) { weapons_.push_back(w.first); weapon_ids_.push_back(w.second); }
    weapons_.push_back("===== Vehicle-mounted guns (may do nothing on foot) =====");
    weapon_ids_.push_back(-1);
    for (auto& w : mounted) { weapons_.push_back(w.first); weapon_ids_.push_back(w.second); }
  }
  // Unlockables (see sr2_dev.h). Names are cached; the unlocked flag is read live.
  void RefreshUnlocks(const uint8_t* base) {
    unlocks_.clear();
    if (!Readable(base + sr2dev::kUnlockCount, 4)) return;
    const uint32_t count = Rd32(base, sr2dev::kUnlockCount);
    if (count == 0 || count > sr2dev::kUnlockMax) return;
    for (uint32_t i = 0; i < count; ++i) {
      const uint32_t e = sr2dev::kUnlockList + sr2dev::kUnlockSize * i;
      std::string name;
      if (Readable(base + e, sr2dev::kUnlockSize)) {
        name = Utf16(base, Rd32(base, e + 0xAC));
        const uint32_t alt = Rd32(base, e + 0xB4);
        if (name.empty() && GuestPtr(alt) && Readable(base + alt, 64)) Printable(base + alt, 64, name, 3);
      }
      if (name.empty()) name = "reward " + std::to_string(i);
      unlocks_.push_back(name);
    }
  }
  static constexpr int kTabs = 6;
  static constexpr int kUnlockHead = 2;  // "unlock all" rows above the list
  // World tab rows: each press of A steps to the next preset.
  static float NextPreset(float now, const float* v, int n) {
    for (int i = 0; i < n; ++i) {
      if (v[i] == now) return v[(i + 1) % n];
    }
    return v[0];
  }
  void WorldUse(int row) {
    static const float kDist[] = {1.0f, 1.25f, 1.5f, 2.0f, 3.0f, 4.0f};
    static const float kClip[] = {10000.0f, 15000.0f, 20000.0f, 40000.0f};
    static const float kShadow[] = {-1.0f, 200.0f, 300.0f, 500.0f};
    if (row == 0) sr2dev::draw_distance.store(NextPreset(sr2dev::draw_distance.load(), kDist, 6));
    if (row == 1) sr2dev::far_clip.store(NextPreset(sr2dev::far_clip.load(), kClip, 4));
    if (row == 2) sr2dev::shadow_dist.store(NextPreset(sr2dev::shadow_dist.load(), kShadow, 4));
    static const float kJump[] = {5.0f, 7.0f, 10.0f, 14.0f, 20.0f};
    if (row == 4) sr2dev::car_jump_speed.store(NextPreset(sr2dev::car_jump_speed.load(), kJump, 5));
    if (row == 8) {
      // Anti-aliasing on the finished frame: none -> FXAA -> FXAA extreme.
      // Not switchable while running; see the launch setting SR2_AA (Play.cmd).
    }
    if (row == 9) {
      sr2dev::veh_onfoot.store(!sr2dev::veh_onfoot.load());
      sr2dev::veh_onfoot_dirty.store(true);
    }
    if (row == 7) {
      sr2dev::vignette_off.store(!sr2dev::vignette_off.load());
      sr2dev::vignette_dirty.store(true);
    }
    static const float kAir[] = {0.0f, 8.0f, 14.0f, 25.0f, 40.0f};
    if (row == 6) sr2dev::air_control.store(NextPreset(sr2dev::air_control.load(), kAir, 5));
    if (row == 5) {
      sr2dev::grading_mode.store((sr2dev::grading_mode.load() + 1) % 4);
      sr2dev::grading_dirty.store(true);
    }
    if (row == 3) {
      sr2dev::draw_distance.store(1.0f);
      sr2dev::far_clip.store(10000.0f);
      sr2dev::shadow_dist.store(-1.0f);
    }
    sr2dev::world_dirty.store(true);
  }
  // Powers tab (sr2_powers.h). Only posts settings and requests; the game thread does the rest.
  static constexpr int kPowerRows = 15;
  void PowersUse(int row) {
    using namespace sr2powers;
    static const float kStrength[] = {12.0f, 18.0f, 22.0f, 30.0f, 40.0f};
    static const float kLift[] = {0.0f, 3.0f, 5.0f, 8.0f, 12.0f};
    static const float kRange[] = {15.0f, 25.0f, 35.0f, 50.0f};
    static const float kCone[] = {20.0f, 35.0f, 50.0f, 70.0f, 180.0f};
    if (row == 0) push_request.store(true);
    if (row == 1) enabled.store(!enabled.load());
    if (row == 2) chord_enabled.store(!chord_enabled.load());
    if (row == 3) push_strength.store(NextPreset(push_strength.load(), kStrength, 5));
    if (row == 4) push_lift.store(NextPreset(push_lift.load(), kLift, 5));
    if (row == 5) push_range.store(NextPreset(push_range.load(), kRange, 4));
    if (row == 6) push_cone.store(NextPreset(push_cone.load(), kCone, 5));
    if (row == 7) push_own_vehicle.store(!push_own_vehicle.load());
    if (row == 8) push_wake.store(!push_wake.load());
    static const float kDashDist[] = {4.0f, 6.0f, 8.0f, 10.0f, 14.0f};
    if (row == 9) sr2dash::enabled.store(!sr2dash::enabled.load());
    if (row == 10) sr2dash::distance.store(NextPreset(sr2dash::distance.load(), kDashDist, 5));
    if (row == 11) show_controls.store(!show_controls.load());
    // SR2's own anim_actions names; "" = none.
    static const char* const kPushAnims[] = {"melee grab throw forward", "kick", ""};
    static const char* const kDashAnims[] = {"", "dive"};
    auto next = [](Anim a, const char* const* v, int n) {
      const std::string now = AnimName(a);
      int i = 0;
      while (i < n && now != v[i]) ++i;
      SetAnimName(a, v[(i + 1) % n]);
    };
    if (row == 12) next(Anim::Push, kPushAnims, 3);
    if (row == 13) next(Anim::Dash, kDashAnims, 2);
    if (row == 14) sr2statue::enabled.store(!sr2statue::enabled.load());
  }
  int TabStep(uint32_t before) const {
    const uint32_t hit = open_ ? (pad_now_ & ~before) : 0;
    if (hit & 0x0004) return -1;             // D-pad left
    if (hit & (0x0008 | 0x4000)) return 1;   // D-pad right, X
    return 0;
  }
  void GoTab(int t) {
    tab_sel_[tab_] = sel_;
    tab_ = (t + kTabs) % kTabs;
    sel_ = tab_sel_[tab_];
    key_moved_ = -1;
  }
  bool PadY(uint32_t before) const { return open_ && ((pad_now_ & ~before) & 0x8000) != 0; }

  // Pad button newly pressed, with auto-repeat while held (for the D-pad).
  bool PadHit(uint32_t buttons, uint32_t mask, bool repeat) {
    const auto now = std::chrono::steady_clock::now();
    const bool down = (buttons & mask) == mask;
    const bool was = (pad_prev_ & mask) == mask;
    if (down && !was) {
      if (repeat) pad_next_repeat_ = now + std::chrono::milliseconds(380);
      return true;
    }
    if (down && repeat && now >= pad_next_repeat_) {
      pad_next_repeat_ = now + std::chrono::milliseconds(70);
      return true;
    }
    return false;
  }

  void OnDraw(ImGuiIO& io) override {
    (void)io;
    const uint32_t pad = sr2dev::pad_buttons.load(std::memory_order_relaxed);
    const bool pad_toggle = PadHit(pad, 0x00C0 /*L3 + R3*/, false);
    if (Pressed(0x71 /*VK_F2*/, key_f2_) || pad_toggle || (open_ && PadHit(pad, 0x2000 /*B*/, false))) {
      open_ = !open_;
      if (open_) {
        names_.clear();
        vehicles_.clear();
        weapons_.clear();
        unlocks_.clear();
      }
    }
    const bool pad_down = open_ && PadHit(pad, 0x0002, true), pad_up = open_ && PadHit(pad, 0x0001, true);
    const bool pad_pgdn = open_ && PadHit(pad, 0x0200 /*RB*/, true), pad_pgup = open_ && PadHit(pad, 0x0100 /*LB*/, true);
    const bool pad_a = open_ && PadHit(pad, 0x1000 /*A*/, false);
    pad_before_ = pad_prev_;
    pad_now_ = pad;
    pad_prev_ = pad;
    sr2dev::menu_open.store(open_, std::memory_order_relaxed);
    // Car jump: left stick click, or J. The hook only acts if the player is in a car.
    {
      // Left stick click on its own (with the right stick it opens this menu instead).
      const bool pulled = (pad & 0x00C0) == 0x0040 && (pad_jump_prev_ & 0x0040) == 0;
      pad_jump_prev_ = pad;
      const bool key = Pressed(0x4A /*J*/, key_j_);
      if (!open_ && (pulled || key)) sr2dev::car_jump_request.store(true);
    }
    if (!open_) return;
    const uint8_t* base = membase_ ? membase_() : nullptr;
    if (!base) return;
    if (names_.empty()) Refresh(base);
    if (vehicles_.empty()) RefreshVehicles(base);
    if (weapons_.empty()) RefreshWeapons(base);
    if (unlocks_.empty()) RefreshUnlocks(base);

    // Six lists. D-pad left/right, X, or the Left/Right keys switch.
    {
      int step = TabStep(pad_before_);
      if (Pressed(0x25 /*VK_LEFT*/, key_left_)) step = -1;
      if (Pressed(0x27 /*VK_RIGHT*/, key_right_)) step = 1;
      if (step) GoTab(tab_ + step);
    }
    if (PadY(pad_before_) || Pressed(0x47 /*G*/, key_g_)) {
      sr2dev::spawn_in_front.store(!sr2dev::spawn_in_front.load());
    }
    const int n = tab_ == 0 ? int(names_.size())
                : tab_ == 1 ? int(vehicles_.size())
                : tab_ == 2 ? int(weapons_.size())
                : tab_ == 3 ? (unlocks_.empty() ? 0 : int(unlocks_.size()) + kUnlockHead)
                : tab_ == 4 ? 10
                : kPowerRows;
    if (Pressed(0x28 /*VK_DOWN*/, key_down_) || pad_down) ++sel_;
    if (Pressed(0x26 /*VK_UP*/, key_up_) || pad_up) --sel_;
    if (Pressed(0x22 /*VK_NEXT*/, key_pgdn_) || pad_pgdn) sel_ += 10;
    if (Pressed(0x21 /*VK_PRIOR*/, key_pgup_) || pad_pgup) sel_ -= 10;
    if (sel_ >= n) sel_ = n - 1;
    if (sel_ < 0) sel_ = 0;
    const bool enter = Pressed(0x0D /*VK_RETURN*/, key_enter_) || pad_a;

    ImGui::SetNextWindowPos(ImVec2(20.0f, 60.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(460.0f, 560.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.88f);
    if (ImGui::Begin("Saints Row 2 dev menu  (F2 or L3+R3)", &open_, ImGuiWindowFlags_NoSavedSettings)) {
      ImGui::TextUnformatted("Frame cap:");
      static const int kCaps[] = {30, 60, 90, 120, 0};
      for (int cap : kCaps) {
        ImGui::SameLine();
        char label[16];
        std::snprintf(label, sizeof(label), cap ? "%d" : "none", cap);
        if (ImGui::SmallButton(label)) sr2dev::fps_cap_override.store(cap);
      }
      const bool front = sr2dev::spawn_in_front.load();
      ImGui::Text("Vehicles:");
      ImGui::SameLine();
      if (ImGui::SmallButton(front ? "spawn in front of me  (Y)" : "add to garage  (Y)")) {
        sr2dev::spawn_in_front.store(!front);
      }
      ImGui::Separator();
      static const char* const kTabNames[kTabs] = {"Cheats", "Vehicles", "Weapons", "Unlocks", "World", "Powers"};
      for (int t = 0; t < kTabs; ++t) {
        char tl[32];
        std::snprintf(tl, sizeof(tl), t == tab_ ? "[%s]" : " %s ", kTabNames[t]);
        if (t) ImGui::SameLine();
        if (ImGui::SmallButton(tl) && t != tab_) GoTab(t);
      }
      ImGui::TextUnformatted("D-pad left/right or X: next list");
      ImGui::Text("%d entries    D-pad / LB RB: move    A: use    B: close", n);
      if (n == 0) {
        ImGui::TextWrapped("The game has not loaded this table yet. Close and reopen this "
                           "menu once you are in the game.");
      }
      ImGui::BeginChild("##list", ImVec2(0, 0), true);
      if (tab_ == 0) {
        for (int i = 0; i < n; ++i) {
          const uint32_t e = entries_[i];
          if (!e) continue;
          if (!Readable(base + e, 4)) continue;
          const bool toggle = base[e] != 0, active = base[e + 1] != 0;
          char label[160];
          std::snprintf(label, sizeof(label), "%3d  %s%s##c%d", i, names_[i].c_str(),
                        toggle ? (active ? "   [ON]" : "   [off]") : "", i);
          const bool clicked = ImGui::Selectable(label, i == sel_);
          if (i == sel_ && (key_moved_ != sel_)) ImGui::SetScrollHereY(0.5f);
          if (clicked) sel_ = i;
          if (clicked || (enter && i == sel_)) sr2dev::cheat_request.store(i);
        }
      } else if (tab_ == 2) {
        for (int i = 0; i < n; ++i) {
          char label[160];
          std::snprintf(label, sizeof(label), "%s%s##w%d", weapon_ids_[i] < 0 ? "" : "   ",
                        weapons_[i].c_str(), i);
          const bool clicked = ImGui::Selectable(label, i == sel_);
          if (i == sel_ && (key_moved_ != sel_)) ImGui::SetScrollHereY(0.5f);
          if (clicked) sel_ = i;
          if ((clicked || (enter && i == sel_)) && weapon_ids_[i] >= 0) {
            sr2dev::weapon_request.store(weapon_ids_[i]);
          }
        }
      } else if (tab_ == 3) {
        const bool busy = sr2dev::unlock_all.load();
        for (int i = 0; i < n; ++i) {
          char label[200];
          const int u = i - kUnlockHead;
          if (i == 0) {
            std::snprintf(label, sizeof(label), busy ? ">>> unlocking everything... (A: stop)##u0"
                                                     : ">>> UNLOCK ALL REWARDS (saved with your game)##u0");
          } else if (i == 1) {
            std::snprintf(label, sizeof(label), ">>> Unlock all shop stock##u1");
          } else {
            const uint32_t e = sr2dev::kUnlockList + sr2dev::kUnlockSize * uint32_t(u);
            const bool have = Readable(base + e, sr2dev::kUnlockSize) && base[e + 0xC4] != 0;
            std::snprintf(label, sizeof(label), "%s  %s##u%d", have ? "[x]" : "[ ]",
                          unlocks_[u].c_str(), i);
          }
          const bool clicked = ImGui::Selectable(label, i == sel_);
          if (i == sel_ && (key_moved_ != sel_)) ImGui::SetScrollHereY(0.5f);
          if (clicked) sel_ = i;
          if (clicked || (enter && i == sel_)) {
            if (i == 0) sr2dev::unlock_all.store(!busy);
            else if (i == 1) sr2dev::shops_unlock_request.store(true);
            else sr2dev::unlock_request.store(u);
          }
        }
      } else if (tab_ == 4) {
        for (int i = 0; i < n; ++i) {
          char label[160];
          const float sd = sr2dev::shadow_dist.load();
          if (i == 0) std::snprintf(label, sizeof(label), "Draw distance (city objects):  %.2fx##x0", sr2dev::draw_distance.load());
          if (i == 1) std::snprintf(label, sizeof(label), "Far clip:  %.0f  (shipped 10000)##x1", sr2dev::far_clip.load());
          if (i == 2 && sd < 0.0f) std::snprintf(label, sizeof(label), "Shadow distance:  game default (125 day, 60 night)##x2");
          if (i == 2 && sd >= 0.0f) std::snprintf(label, sizeof(label), "Shadow distance:  %.0f##x2", sd);
          if (i == 3) std::snprintf(label, sizeof(label), "Reset the three above to shipped##x3");
          if (i == 4) std::snprintf(label, sizeof(label), "Car jump strength:  %.0f m/s up  (left stick click or J)##x4", sr2dev::car_jump_speed.load());
          if (i == 8) {
            static const char* const kAa[3] = {"none (sharpest)  [launch setting SR2_AA]",
                                               "FXAA  [launch setting SR2_AA]",
                                               "FXAA extreme  [launch setting SR2_AA]"};
            const int m = aa_ ? aa_(-1) : 0;
            std::snprintf(label, sizeof(label), "Anti-aliasing:  %s##x8", kAa[m < 0 || m > 2 ? 0 : m]);
          }
          if (i == 9) {
            std::snprintf(label, sizeof(label), "Vehicle guns usable on foot:  %s##x9",
                          sr2dev::veh_onfoot.load() ? "ON  (give them from the Weapons tab)" : "off");
          }
          if (i == 7) {
            std::snprintf(label, sizeof(label), "Screen vignette overlay:  %s##x7",
                          sr2dev::vignette_off.load() ? "removed" : "as shipped");
          }
          if (i == 6) {
            const float ac = sr2dev::air_control.load();
            if (ac > 0.0f) std::snprintf(label, sizeof(label), "Car air control:  strength %.0f  (left stick while airborne)##x6", ac);
            else std::snprintf(label, sizeof(label), "Car air control:  off##x6");
          }
          if (i == 5) {
            static const char* const kGrade[4] = {"as shipped (washed out, tinted)",
                                                  "half way to neutral", "neutral (full colour, no tint)",
                                                  "vivid (some tint, more colour and contrast)"};
            std::snprintf(label, sizeof(label), "Colour grading:  %s##x5", kGrade[sr2dev::grading_mode.load() % 4]);
          }
          const bool clicked = ImGui::Selectable(label, i == sel_);
          if (clicked) sel_ = i;
          if (clicked || (enter && i == sel_)) WorldUse(i);
        }
        ImGui::Separator();
        ImGui::TextWrapped("A steps to the next value. More distance means more draws per frame; "
                           "watch the FPS counter and step back if it drops.");
      } else if (tab_ == 5) {
        using namespace sr2powers;
        for (int i = 0; i < n; ++i) {
          char label[160];
          if (i == 0) std::snprintf(label, sizeof(label), ">>> Force Push now##p0");
          if (i == 1) std::snprintf(label, sizeof(label), "Powers:  %s##p1", enabled.load() ? "ON" : "off");
          if (i == 2) std::snprintf(label, sizeof(label), "Pad: hold LB + tap X (on foot):  %s##p2", chord_enabled.load() ? "ON" : "off");
          if (i == 3) std::snprintf(label, sizeof(label), "Push strength:  %.0f m/s##p3", push_strength.load());
          if (i == 4) std::snprintf(label, sizeof(label), "Lift:  %.0f m/s up##p4", push_lift.load());
          if (i == 5) std::snprintf(label, sizeof(label), "Range:  %.0f m##p5", push_range.load());
          if (i == 6) std::snprintf(label, sizeof(label), "Cone:  %.0f degrees each side##p6", push_cone.load());
          if (i == 7) std::snprintf(label, sizeof(label), "Push the car I am in:  %s##p7", push_own_vehicle.load() ? "yes" : "no");
          if (i == 8) std::snprintf(label, sizeof(label), "Wake parked cars first:  %s##p8", push_wake.load() ? "yes" : "no (they will not move)");
          if (i == 9) std::snprintf(label, sizeof(label), "Force Dash (LB + A on foot):  %s##p9", sr2dash::enabled.load() ? "ON" : "off");
          if (i == 10) std::snprintf(label, sizeof(label), "Dash distance:  %.0f m##p10", sr2dash::distance.load());
          if (i == 11) std::snprintf(label, sizeof(label), "Controls hint on screen:  %s##p11", show_controls.load() ? "shown" : "hidden");
          if (i == 14) std::snprintf(label, sizeof(label), "Statue test box on the player:  %s##p14", sr2statue::enabled.load() ? "shown" : "hidden");
          if (i == 12 || i == 13) {
            const std::string a = AnimName(i == 12 ? Anim::Push : Anim::Dash);
            std::snprintf(label, sizeof(label), "%s animation:  %s%s##p%d", i == 12 ? "Push" : "Dash",
                          a.empty() ? "none" : a.c_str(), a == "dive" ? " (ends lying down)" : "", i);
          }
          const bool clicked = ImGui::Selectable(label, i == sel_);
          if (clicked) sel_ = i;
          if (clicked || (enter && i == sel_)) PowersUse(i);
        }
        ImGui::Separator();
        ImGui::TextUnformatted("Controls (on foot): hold LB, then");
        ImGui::TextUnformatted("   X  Force Push      A  Force Dash");
        ImGui::TextWrapped("Force Push throws every vehicle in the cone in front of you. Force Dash "
                           "moves you 6 m forward and stops at walls. With the "
                           "chord on, LB reaches the game when you let go of it, so quick throw "
                           "happens on release.");
      } else {
        for (int i = 0; i < n; ++i) {
          char label[160];
          std::snprintf(label, sizeof(label), "%3d  %s##v%d", i, vehicles_[i].c_str(), i);
          const bool clicked = ImGui::Selectable(label, i == sel_);
          if (i == sel_ && (key_moved_ != sel_)) ImGui::SetScrollHereY(0.5f);
          if (clicked) sel_ = i;
          if ((clicked || (enter && i == sel_)) && vehicle_codes_[i] >= 0) {
            sr2dev::vehicle_request.store(vehicle_codes_[i]);
          }
        }
      }
      key_moved_ = sel_;
      ImGui::EndChild();
    }
    ImGui::End();
  }

 private:
  std::function<uint8_t*()> membase_;
  std::function<int(int)> aa_;
  std::vector<std::string> names_;
  std::vector<uint32_t> entries_;
  bool open_ = false, dumped_ = false;
  bool key_f2_ = false, key_down_ = false, key_up_ = false, key_pgdn_ = false,
       key_pgup_ = false, key_enter_ = false;
  int sel_ = 0, key_moved_ = -1;
  std::vector<std::string> vehicles_;
  std::vector<int> vehicle_codes_;
  bool vehicles_dumped_ = false;
  int tab_ = 0, sel_other_ = 0;
  int tab_sel_[6] = {0, 0, 0, 0, 0, 0};
  std::vector<std::string> weapons_, unlocks_;
  std::vector<int> weapon_ids_;
  uint32_t pad_before_ = 0, pad_now_ = 0;
  bool key_left_ = false, key_right_ = false, key_g_ = false, key_j_ = false;
  uint32_t pad_jump_prev_ = 0;
  uint32_t pad_prev_ = 0;
  std::chrono::steady_clock::time_point pad_next_repeat_{};
};

class Sr2App : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<Sr2App>(new Sr2App(ctx, "sr2",
        PPCImageConfig));
  }

  // Override virtual hooks for customization:
  // void OnPostInitLogging() override {}
  // Same defaults sp00nznet/saintsrow (MIT) sets for Saints Row 1:
  // - The GPU is a runtime-loaded plugin in SDK 0.10+. With gpu_plugin empty
  //   every Vd* kernel call is ignored and the window stays black.
  // - Keyboard/mouse controller emulation is off by default, so with no
  //   gamepad nothing reaches the game. --no-mnk_mode still wins.
  void OnPreSetup(rex::RuntimeConfig& config) override {
    if (config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
    if (rex::cvar::GetFlagByName("mnk_mode") != "true") {
      rex::cvar::SetFlagByName("mnk_mode", "true");
    }
  }
  // void OnLoadXexImage(std::string& xex_image) override {}
  // Single-pass rendering (the addresses below were found in this game's own image).
  //
  // The game has three tables of 9 render configs, 156 bytes each: +0 MSAA (0/1/2 =
  // 1x/2x/4x), +12 tile count, +20 tile rects (x1,y1,x2,y2). In game it picks the 960x640
  // 4x-MSAA config that splits the screen into two 480-wide tiles ("predicated tiling",
  // because 4x MSAA does not fit the Xbox 360's 10 MB of EDRAM in one piece). The replayed
  // per-tile command buffers are what the asynchronous GPU thread gets wrong: every
  // resolve arrived with the other tile's rectangle and the 3D scene stayed black.
  // Before any game code runs, every config becomes 1x MSAA with one full-frame tile.
  // Set SR2_TILING=1 in the environment to keep the original configs.
  void OnPostLoadXexImage() override {
    REXLOG_INFO("Settings: guest refresh {} Hz, vsync {}, resolution scale {}, post effect {}",
                rex::cvar::GetFlagByName("video_mode_refresh_rate"),
                rex::cvar::GetFlagByName("vsync"), rex::cvar::GetFlagByName("resolution_scale"),
                rex::cvar::GetFlagByName("swap_post_effect"));
    if (const char* keep = std::getenv("SR2_TILING"); keep && keep[0] == '1') {
      REXLOG_INFO("Render configs: left as shipped (SR2_TILING=1)");
      return;
    }
    uint8_t* base = runtime()->memory()->virtual_membase();
    auto rd = [&](uint32_t a) {
      uint32_t v;
      std::memcpy(&v, base + a, 4);
      return __builtin_bswap32(v);
    };
    auto wr = [&](uint32_t a, uint32_t v) {
      v = __builtin_bswap32(v);
      std::memcpy(base + a, &v, 4);
    };
    static constexpr uint32_t kTables[] = {0x82B63120 /*1280x720*/, 0x82B636A0 /*640x480*/,
                                           0x82B63C20 /*960x640*/};
    static constexpr uint32_t kFullW[] = {1280, 640, 960};
    static constexpr uint32_t kFullH[] = {720, 480, 640};
    for (int t = 0; t < 3; ++t) {
      const uint32_t tb = kTables[t];
      // Entry 0 of each table must be the plain 1x, one-tile, full-frame config;
      // anything else means this is not the image these addresses came from.
      if (rd(tb) != 0 || rd(tb + 12) != 1 || rd(tb + 28) != kFullW[t] || rd(tb + 32) != kFullH[t]) {
        REXLOG_WARN("Render configs: table {:08X} does not look as expected, not patched", tb);
        continue;
      }
      int changed = 0;
      for (uint32_t i = 0; i < 9; ++i) {
        const uint32_t e = tb + i * 156;
        if (rd(e) == 0 && rd(e + 12) == 1) continue;
        wr(e, 0);        // 1x MSAA
        wr(e + 12, 1);   // one tile
        wr(e + 20, 0);
        wr(e + 24, 0);
        wr(e + 28, kFullW[t]);
        wr(e + 32, kFullH[t]);
        ++changed;
      }
      REXLOG_INFO("Render configs: table {:08X} ({}x{}): {} of 9 set to 1x, one tile", tb,
                  kFullW[t], kFullH[t], changed);
    }
  }
  // void OnPostSetup() override {}
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    dev_menu_ = std::make_unique<Sr2DevMenuDialog>(drawer, [this]() -> uint8_t* {
      auto* rt = runtime();
      return rt && rt->memory() ? rt->memory()->virtual_membase() : nullptr;
    }, [](int) -> int {
      // The effect is chosen when the GPU starts (the setter is not exported to the game),
      // so this only reports the launch setting.
      const std::string v = rex::cvar::GetFlagByName("swap_post_effect");
      return v == "fxaa" ? 1 : v == "fxaa_extreme" ? 2 : 0;
    });
    statue_dialog_ = std::make_unique<Sr2StatueDialog>(drawer, [this]() -> rex::graphics::CommandProcessor* {
      auto* rt = runtime();
      if (!rt) return nullptr;
      auto* gs = static_cast<rex::graphics::GraphicsSystem*>(rt->graphics_system());
      return gs ? gs->command_processor() : nullptr;
    });
    controls_dialog_ = std::make_unique<Sr2ControlsDialog>(drawer);
    if (const char* v = std::getenv("SR2_FPS"); v && v[0] == '0') return;
    fps_dialog_ = std::make_unique<Sr2FpsDialog>(drawer, [this]() -> uint32_t {
      auto* rt = runtime();
      if (!rt) return 0;
      auto* gs = static_cast<rex::graphics::GraphicsSystem*>(rt->graphics_system());
      if (!gs) return 0;
      auto* cp = gs->command_processor();
      return cp ? cp->counter() : 0;
    }, []() -> double {
      // Matches the SDK's vblank worker: 1 kHz with vsync off, else the guest refresh rate.
      if (rex::cvar::GetFlagByName("vsync") == "false") return 1000.0;
      const double hz = std::atof(rex::cvar::GetFlagByName("video_mode_refresh_rate").c_str());
      return hz >= 24.0 ? (hz > 240.0 ? 240.0 : hz) : 60.0;
    });
  }
  // std::unique_ptr<rex::ui::ImGuiDialog> CreateAchievementsOverlay() override;
  // std::unique_ptr<rex::ui::AchievementNotificationDialog>
  // CreateAchievementNotificationDialog() override;
  void OnShutdown() override {
    fps_dialog_.reset();
    controls_dialog_.reset();
    statue_dialog_.reset();
    dev_menu_.reset();
  }
  // void OnConfigurePaths(rex::PathConfig& paths) override {}

 private:
  std::unique_ptr<Sr2FpsDialog> fps_dialog_;
  std::unique_ptr<Sr2ControlsDialog> controls_dialog_;
  std::unique_ptr<Sr2StatueDialog> statue_dialog_;
  std::unique_ptr<Sr2DevMenuDialog> dev_menu_;
};
