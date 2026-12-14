#!/usr/bin/env python3
"""Developer tool: cuts the entries of this game (CJRP, CJRE) out of an R4 / Action Replay database (usrcheat.dat) and writes
src/app/cheats_db.c, so the game ships its codes and players never need the database.   usage: python tools/cheatdb/embed.py <usrcheat.dat>

Left out: anything that removes the game's copy check (it stays as the game has it), Wi-Fi service bypasses and the DS backlight."""
import os, re, struct, sys

LEFT_OUT = re.compile(r"piracy|wfc|backlight", re.I)


def filtered(blk):
    """the block without the left-out codes: same format, folder and item counts adjusted"""
    p = blk.index(b"\0") + 1
    p = (p + 3) & ~3
    head, items = blk[:p], struct.unpack_from("<H", blk, p)[0]
    rest = blk[p + 2:p + 36]
    p += 36
    out, folder, left = [], None, 0                      # out: [folder or None, bytes]
    for _ in range(items):
        start = p
        count, flags = struct.unpack_from("<HH", blk, p)
        name_end = blk.index(b"\0", p + 4)
        name = blk[p + 4:name_end].decode("utf-8", "replace")
        p = blk.index(b"\0", name_end + 1) + 1
        p = (p + 3) & ~3
        if flags & 0x1000:
            folder, left = {"raw": blk[start:p], "children": [], "skip": bool(LEFT_OUT.search(name))}, count
            out.append(folder)
            if not left:
                folder = None
            continue
        p += 4 + 4 * (struct.unpack_from("<I", blk, p)[0] & 0xFFFFFF)
        keep = not LEFT_OUT.search(name)
        if folder is None:
            if keep:
                out.append(blk[start:p])
        else:
            if keep and not folder["skip"]:
                folder["children"].append(blk[start:p])
            left -= 1
            if not left:
                folder = None
    body, n = b"", 0
    for e in out:
        if isinstance(e, dict):
            if not e["children"]:
                continue
            body += struct.pack("<H", len(e["children"])) + e["raw"][2:] + b"".join(e["children"])
            n += 1 + len(e["children"])
        else:
            body += e
            n += 1
    return head + struct.pack("<H", n) + rest + body


def main():
    d = open(sys.argv[1], "rb").read()
    ents, p = [], 0x100
    while True:
        gid = d[p:p + 4]
        crc, off = struct.unpack("<IQ", d[p + 4:p + 16])
        if not off:
            break
        ents.append((gid, crc, off))
        p += 16
    offs = sorted(e[2] for e in ents) + [len(d)]
    out = ["/* Cheat codes of this game (EU CJRP, USA CJRE), cut out of a community R4 / Action Replay database by tools/cheatdb/embed.py. Generated: do not edit. */",
           '#include "cheats.h"', ""]
    rows = []
    for gid in (b"CJRP", b"CJRE"):
        e = [x for x in ents if x[0] == gid]
        if not e:
            sys.exit("no entry for %s" % gid)
        e = e[0]
        blk = filtered(d[e[2]:min(o for o in offs if o > e[2])])
        name = gid.decode().lower()
        out.append("static const unsigned char db_%s[%d] = {" % (name, len(blk)))
        out += ["  " + ",".join(str(b) for b in blk[i:i + 24]) + "," for i in range(0, len(blk), 24)]
        out.append("};")
        rows.append('    { "%s", 0x%08XU, db_%s, sizeof db_%s },' % (gid.decode(), e[1], name, name))
    out += ["", "const CheatBlock g_cheat_blocks[] = {"] + rows + ["    { 0, 0, 0, 0 }", "};", ""]
    open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "src", "app", "cheats_db.c"), "w", newline="\n").write("\n".join(out))


main()
