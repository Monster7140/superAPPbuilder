"""Check that Windows programs are built for the expected CPU (32-bit x86 or 64-bit x64).

    python tools/check_pe.py 32 dist/SuperGUIAppBuilder.exe dist/sgab_player.exe dist/sgab_launcher.exe

Prints the type of every file and exits with 1 if any is not of the expected type.
"""
import struct
import sys

MACHINES = {0x014C: "x86 (32-bit)", 0x8664: "x64 (64-bit)", 0xAA64: "ARM64", 0x01C4: "ARM"}
WANT = {"32": 0x014C, "64": 0x8664}


def machine(path):
    with open(path, "rb") as f:
        dos = f.read(64)
        if len(dos) < 64 or dos[:2] != b"MZ":
            return None
        f.seek(struct.unpack_from("<I", dos, 0x3C)[0])
        pe = f.read(6)
        if pe[:4] != b"PE\0\0":
            return None
        return struct.unpack_from("<H", pe, 4)[0]


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in WANT:
        print(__doc__)
        return 2
    want = WANT[sys.argv[1]]
    bad = 0
    for p in sys.argv[2:]:
        m = machine(p)
        name = MACHINES.get(m, "not a Windows program" if m is None else hex(m))
        ok = m == want
        bad += not ok
        print("%-4s %-16s %s" % ("ok" if ok else "BAD", name, p))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
