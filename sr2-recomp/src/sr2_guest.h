// Saints Row 2 recomp: guest memory helpers shared by the hooks.
#pragma once

#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace sr2guest {

// True if guest bytes [a, a+n) are committed, readable host pages. Page-based on purpose, with
// no address-range rule: live pointers sit both below 0x80000000 (rigid bodies) and above
// 0xA0000000 (the Lua state was at 0xA9BCF740; a range rule copied from TFU rejected it).
// Every page the span touches is checked; each VirtualQuery result covers a whole region.
inline bool Readable(const uint8_t* base, uint32_t a, uint32_t n) {
  if (n == 0) n = 1;
  const uint64_t end = uint64_t(a) + n;
  if (end > 0x100000000ull) return false;  // past the 4 GB guest space: not an address at all
#if defined(_WIN32)
  uint64_t p = a & ~0xFFFull;
  while (p < end) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(base + p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
        !(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                         PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)))
      return false;
    p = uint64_t(static_cast<const uint8_t*>(mbi.BaseAddress) - base) + mbi.RegionSize;
  }
  return true;
#else
  return a >= 0x1000;
#endif
}

}  // namespace sr2guest
