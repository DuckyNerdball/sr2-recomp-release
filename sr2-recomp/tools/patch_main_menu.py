#!/usr/bin/env python3
"""Make the Saints Row 2 main menu open with CONTINUE highlighted.

The menu script (main_menu.lua inside vint_docs.vpp_xbox2) highlights CONTINUE only when
the game reports a continue save at the moment the menu is built; in the recomp that
report is false at that point, so NEW GAME is highlighted and one stray A press starts a
new game. This edits two lines of that script in your own extracted copy:

  1. the menu always opens on item 0 (CONTINUE);
  2. if CONTINUE finds nothing to load, the game no longer falls through to NEW GAME.

Nothing from the game is stored in this file: the script is recognised by the SHA-1 of its
text and changed at three byte positions (two characters become a comment marker, one digit
becomes 0). A script with any other hash is left alone.
The packfile is patched in place: same script length, recompressed in 2048-byte flushed
chunks like the original, inside its original 2 KB-aligned slot. The original packfile is
kept next to it as *.orig.

Usage: python patch_main_menu.py <extracted dir>          apply
       python patch_main_menu.py <extracted dir> --restore put the original back
"""
import hashlib, os, shutil, struct, sys, zlib

ALIGN = 0x800
# main_menu.lua as shipped on the supported disc, and after the edits below.
SHA1_SHIPPED = "e770a0f8f9a18bfedeecf99447b052592e9e3434"
SHA1_PATCHED = "b6af1eab3199239fb4c899dc77b441b32f30fab7"
# (offset in the script, new byte). The length never changes.
EDITS = [(10214, 0x2D), (10215, 0x2D), (14463, 0x30)]


def al(x):
    return (x + ALIGN - 1) // ALIGN * ALIGN


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    path = os.path.join(sys.argv[1], "packfiles", "xbox2", "vint_docs.vpp_xbox2")
    orig = path + ".orig"
    if "--restore" in sys.argv:
        if not os.path.exists(orig):
            sys.exit("no .orig to restore")
        shutil.copyfile(orig, path)
        print("restored", path)
        return
    d = bytearray(open(path, "rb").read())
    magic, ver = struct.unpack_from(">II", d, 0)
    if magic != 0x51890ACE or ver != 4:
        sys.exit("not a version 4 packfile")
    count, psize, isize, nsize, esize, usize, csize_total = struct.unpack_from(">7I", d, 0x154)
    ioff = 0x800
    noff = ioff + al(isize)
    eoff = noff + al(nsize)
    pos = eoff + al(esize)
    names = bytes(d[noff:noff + nsize])
    target = None
    for i in range(count):
        e = ioff + i * 28
        n, _x, _u0, _off, size, cs, _u1 = struct.unpack_from(">7I", d, e)
        name = names[n:names.index(b"\0", n)]
        if name == b"main_menu":
            ext_off = _x
            ext = bytes(d[eoff + ext_off:d.index(b"\0", eoff + ext_off)])
            if ext == b"lua":
                target = (e, pos, size, cs)
        pos = al(pos + cs)
    if not target:
        sys.exit("main_menu.lua not found in the packfile")
    e, pos, size, cs = target
    raw = zlib.decompressobj().decompress(bytes(d[pos:pos + cs]))
    if len(raw) != size:
        sys.exit("unexpected size after decompressing main_menu.lua")
    have = hashlib.sha1(raw).hexdigest()
    if have == SHA1_PATCHED:
        print("already patched")
        return
    if have != SHA1_SHIPPED:
        sys.exit("the menu script is not the expected version; nothing changed")
    buf = bytearray(raw)
    for off, byte in EDITS:
        buf[off] = byte
    new = bytes(buf)
    todo = len(EDITS)
    if hashlib.sha1(new).hexdigest() != SHA1_PATCHED:
        sys.exit("unexpected result after editing; nothing changed")
    # The packer flushed the stream after every 2048 bytes of input (33 sync markers in
    # the original 66 KB script) and the game's loader depends on it: a stream flushed
    # only once at the end crashed the game at boot (2026-11-29).
    c = zlib.compressobj(9)
    comp = b"".join(c.compress(new[i:i + 2048]) + c.flush(zlib.Z_SYNC_FLUSH)
                    for i in range(0, len(new), 2048))
    if len(new) != size:
        sys.exit("edits changed the script length")
    if zlib.decompressobj().decompress(comp) != new:
        sys.exit("recompression self-check failed")
    slot = al(cs)
    if al(len(new)) != al(size):
        sys.exit("edited script no longer fits its uncompressed slot")
    if len(comp) > slot:
        sys.exit("recompressed script does not fit its slot (%d > %d)" % (len(comp), slot))
    if not os.path.exists(orig):
        shutil.copyfile(path, orig)
    d[pos:pos + slot] = comp + bytes(slot - len(comp))
    struct.pack_into(">I", d, e + 16, len(new))
    struct.pack_into(">I", d, e + 20, len(comp))
    # The header totals count 2 KB-aligned slots, and this file is not the last one, so
    # they stay as they are while both sizes remain inside their slots.
    open(path, "wb").write(d)
    print("patched main_menu.lua: %d byte(s), %d -> %d bytes compressed (slot %d)"
          % (todo, cs, len(comp), slot))


if __name__ == "__main__":
    main()
