"""Build an N7 RAW delta with Windows msdelta. Requires 64-bit Python 3.8+."""
import argparse
import ctypes as ct
import hashlib
import os
from pathlib import Path
import struct
import sys

# These rules also define the N7RAW001 wire format read by Delta.cs.
# <8sQQ> magic, source size, target size. For each fixed-size target block:
# <I> byte count, SHA-256(source window + RAW payload), RAW payload (last block may
# be shorter). Include source bytes on both sides to capture shifted data.
MAGIC = b"N7RAW001"
BLOCK = 8 * 1024 * 1024
MARGIN = BLOCK // 2
LIMIT = 160 * 1024 * 1024
RAW = 1

if sys.platform != "win32" or ct.sizeof(ct.c_void_p) != 8:
    raise SystemExit("Use 64-bit Python on Windows.")


class Input(ct.Structure):
    _fields_ = [("start", ct.c_void_p), ("size", ct.c_size_t), ("editable", ct.c_int)]


class Output(ct.Structure):
    _fields_ = [("start", ct.c_void_p), ("size", ct.c_size_t)]


ms = ct.WinDLL("msdelta.dll", use_last_error=True, winmode=0x800)  # System32
ms.CreateDeltaB.argtypes = [
    ct.c_int64, ct.c_int64, ct.c_int64, Input, Input, Input, Input, Input,
    ct.POINTER(ct.c_uint64), ct.c_uint32, ct.POINTER(Output),
]
ms.CreateDeltaB.restype = ct.c_int
ms.DeltaFree.argtypes = [ct.c_void_p]
ms.DeltaFree.restype = ct.c_int


def as_input(data):
    # The caller owns the bytes throughout CreateDeltaB. The explicit length
    # includes all embedded NULs and Editable is false.
    return Input(ct.cast(ct.c_char_p(data), ct.c_void_p), len(data), 0)


def make_block(source, target, out):
    delta = Output()
    timestamp = ct.c_uint64(0)  # fixed FILETIME for reproducible builds
    if not ms.CreateDeltaB(RAW, 0, 0, as_input(source), as_input(target),
                           Input(), Input(), Input(), ct.byref(timestamp),
                           0, ct.byref(delta)):
        raise OSError("CreateDeltaB failed (Windows error %d)." % ct.get_last_error())
    try:
        if not delta.start or not 0 < delta.size <= 2 * BLOCK:
            raise ValueError("Unexpected RAW delta size.")
        out.write(struct.pack("<I", delta.size))
        payload = (ct.c_ubyte * delta.size).from_address(delta.start)
        check = hashlib.sha256(source)
        check.update(payload)
        out.write(check.digest())
        out.write(payload)
    finally:
        if delta.start:
            ms.DeltaFree(delta.start)
    return delta.size


def make(source, target, output):
    with source.open("rb") as src, target.open("rb") as dst:
        ns, nt = os.fstat(src.fileno()).st_size, os.fstat(dst.fileno()).st_size
        if not (0 <= ns <= LIMIT and 0 < nt <= LIMIT):
            raise ValueError("The target must be nonempty and both inputs at most 160 MiB.")
        created = False
        try:
            with output.open("xb") as out:
                created = True
                out.write(struct.pack("<8sQQ", MAGIC, ns, nt))
                for offset in range(0, nt, BLOCK):
                    length = min(BLOCK, nt - offset)
                    first = min(ns, max(0, offset - MARGIN))
                    last = min(ns, offset + length + MARGIN)
                    src.seek(first)
                    old, new = src.read(last - first), dst.read(length)
                    if len(old) != last - first or len(new) != length:
                        raise ValueError("An input file changed while building the patch.")
                    size = make_block(old, new, out)
                    print("Block %d/%d: %d bytes" %
                          (1 + offset // BLOCK, (nt + BLOCK - 1) // BLOCK, size), flush=True)
                if os.fstat(src.fileno()).st_size != ns or os.fstat(dst.fileno()).st_size != nt:
                    raise ValueError("An input file changed while building the patch.")
                print("Patch size: %d bytes" % out.tell(), flush=True)
        except BaseException:
            if created:
                output.unlink(missing_ok=True)
            raise


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "target", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    try:
        make(args.source, args.target, args.output)
    except (OSError, ValueError) as error:
        parser.exit(1, "Error: %s\n" % error)
