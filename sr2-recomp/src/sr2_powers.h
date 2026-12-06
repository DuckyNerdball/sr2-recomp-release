// Saints Row 2 recomp: Force powers (docs/STARKILLER_PLAN.md, Phase 1+). See sr2_powers.cpp.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

struct PPCContext;

namespace sr2powers {

// Settings, written by the dev menu / console, read on the game thread.
inline std::atomic<bool> enabled{false};         // off by default; SR2_POWERS=1 starts with powers on
inline std::atomic<bool> push_request{false};    // fire one Force Push at the next frame
inline std::atomic<float> push_strength{22.0f};  // m/s along the push direction at the player
inline std::atomic<float> push_lift{5.0f};       // m/s added straight up
inline std::atomic<float> push_range{25.0f};     // metres
inline std::atomic<float> push_cone{35.0f};      // half-angle in degrees around the player's forward
inline std::atomic<float> push_spin{1.5f};       // rad/s random-ish tumble
inline std::atomic<bool> push_own_vehicle{false};
inline std::atomic<uint32_t> push_only{0};      // test: push only this object handle, any distance/direction
inline std::atomic<uint32_t> last_spawned{0};   // handle of the last vehicle the dev menu spawned
inline std::atomic<uint32_t> push_when_asleep{0};  // test: push this handle the first frame its island sleeps   // handle of the last vehicle the dev menu spawned
inline std::atomic<bool> push_wake{true};
// Pad chord, on foot only: hold LB, tap X = Force Push (SR2_PUSH_CHORD=0 = off). LB is held back
// from the game while it is down; released without X it reaches the game as a short tap
// (quick throw / human shield on LB release instead of press). In a vehicle the pad is untouched.
inline std::atomic<bool> chord_enabled{true};
inline std::atomic<bool> on_foot{false};          // published by Tick every frame
// On-screen controls hint, bottom left, on foot only (SR2_CONTROLS_HINT=0 = off; Powers tab row).
inline std::atomic<bool> show_controls{true};
// Test aid, only with SR2_TEST_PAD=1: buttons ORed into the real pad until the given steady_clock
// time (ms), before the chord.
inline std::atomic<uint32_t> pad_inject{0};
inline std::atomic<long long> pad_inject_until{0};
inline std::atomic<int> pad_inject_lx{0}, pad_inject_ly{0}, pad_inject_rx{0}, pad_inject_ry{0};  // left stick, -32768..32767          // hkpEntity::activate before the write (SR2_PUSH_WAKE=0 = off)

// One Force Push with explicit parameters (Repulse etc. are the same call with other values).
struct PushParams {
  float strength = 22.0f, lift = 5.0f, range = 25.0f, cone_deg = 35.0f, spin = 1.5f;
  bool own_vehicle = false, wake = true;
  uint32_t only_handle = 0;  // nonzero: only this object, any distance or direction
};
PushParams CurrentPushParams();  // the menu / console settings above
// Game thread only. Returns the number of bodies hit, -1 if it could not fire (reason logged).
int ForcePush(PPCContext& ctx, uint8_t* base, const PushParams& p);
// Research aids: rigid bodies reachable from the local player (console "@probe"); the player
// object and everything it points to, to logs\deep_<tag>.bin (console "@dumpdeep <tag>").
std::string ProbePlayer(uint8_t* base);
std::string DumpDeep(uint8_t* base, const std::string& path);

// Animations played with the powers: SR2's own anim_actions.xtbl names, through the game's
// action_play_do. Empty = none. SR2_POWER_ANIMS=0 starts with all of them off.
// Console "@anim push|dash|dashend [name]" sets or shows one.
enum class Anim { Push, Dash, DashEnd };
std::string AnimName(Anim which);
void SetAnimName(Anim which, const std::string& name);
// Game thread only. Plays the named action on the local player; logs and returns whether it started.
bool PlayAction(PPCContext& ctx, uint8_t* base, const std::string& name);

// Game thread only (frame timer hook).
void Tick(PPCContext& ctx, uint8_t* base);

}  // namespace sr2powers
