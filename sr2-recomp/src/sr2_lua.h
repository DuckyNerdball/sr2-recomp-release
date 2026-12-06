// Saints Row 2 recomp: live Lua console (see sr2_lua.cpp).
#pragma once

#include <cstdint>
#include <string>

struct PPCContext;

namespace sr2lua {
// Any thread: queue a chunk. It runs on the game thread at the next frame.
void Queue(const std::string& code);
// Game thread only: run one chunk now in the game's Lua state, whatever SR2_LUA says (feature
// code, not the console). Returns "ok", the chunk's tostring'd result, or "not run: ..."/"error ...".
std::string Run(PPCContext& ctx, uint8_t* base, const std::string& code);
// Game thread only (frame timer hook): poll run\lua_in.txt and run one queued chunk.
void Tick(PPCContext& ctx, uint8_t* base);
}  // namespace sr2lua
