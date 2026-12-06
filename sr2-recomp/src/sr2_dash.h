// Saints Row 2 recomp: Force Dash (docs/STARKILLER_MVP.md, Track B step 2). See sr2_dash.cpp.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

struct PPCContext;

namespace sr2dash {

// Settings, written by the dev menu / console / pad chord, read on the game thread.
inline std::atomic<bool> enabled{false};        // off by default; SR2_DASH=1 starts with dash on
inline std::atomic<bool> request{false};        // start one dash at the next frame
inline std::atomic<float> distance{6.0f};       // metres along the player's facing
inline std::atomic<float> duration_ms{150.0f};  // how long it takes in open ground

// Game thread only (frame timer hook).
void Tick(PPCContext& ctx, uint8_t* base);

// Test aid, game thread only (console "@warp x y z"): the teleport native's character warp.
std::string WarpTo(PPCContext& ctx, uint8_t* base, float x, float y, float z);

}  // namespace sr2dash
