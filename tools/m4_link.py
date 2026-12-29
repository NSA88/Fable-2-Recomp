"""Verify Windows link providers against the M4 reference without distributing a map."""
from hashlib import sha256
import json
from pathlib import Path
import re
import sys

REFERENCE = "6000a8df99901bbe60258c7287a89dbd2b8ad4693ad96ebce9026587c39be623"


def verify(registration, link_map):
    units = json.loads(Path(__file__).with_name("m4-layout.json").read_text("ascii"))["assignments"]
    names = {name for pc, name in re.findall(r"SetFunction\(0x([A-F0-9]+), (\w+)\)",
                                              registration.read_text(encoding="utf-8"))
             if pc in units}
    if len(names) != 60753:
        raise ValueError(f"Expected 60753 M4 guest registrations, got {len(names)}")
    providers = {}
    with link_map.open(encoding="utf-8", errors="replace") as stream:
        for line in stream:
            fields = line.split()
            if len(fields) >= 4 and fields[0].startswith("0001:") and fields[1] in names:
                providers[fields[1]] = fields[-1]
    if names != providers.keys():
        raise ValueError(f"Missing guest link providers: {sorted(names - providers.keys())[:5]}")
    if sha256(json.dumps(providers, sort_keys=True).encode()).hexdigest() != REFERENCE:
        raise ValueError("Guest providers differ from the M4 link. Inspect fable_2.map before use.")
    print(f"[M4] Verified all {len(providers)} guest link providers")


if __name__ == "__main__":
    verify(Path(sys.argv[1]), Path(sys.argv[2]))
