#!/usr/bin/env python3
"""Pack a linked AuroraOS app ELF as the SDK's AURC container."""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import sys


LOAD_ADDR = 0x22000000
HEADER_FORMAT = "<4sIIIIIIII"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--elf", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--name", default="easyrpg-player")
    args = parser.parse_args()

    elf = Path(args.elf).resolve()
    output = Path(args.output).resolve()
    objcopy = shutil.which("arm-none-eabi-objcopy")
    if not objcopy:
        raise SystemExit("arm-none-eabi-objcopy was not found on PATH")

    payload_path = output.with_suffix(".payload")
    output.parent.mkdir(parents=True, exist_ok=True)
    proc = subprocess.run(
        [objcopy, "-O", "binary", str(elf), str(payload_path)],
        capture_output=True, text=True
    )
    if proc.returncode:
        raise SystemExit((proc.stdout + proc.stderr).strip() or
                         "arm-none-eabi-objcopy failed")

    payload = payload_path.read_bytes()
    payload_path.unlink(missing_ok=True)
    if not payload:
        raise SystemExit("The linked Player payload is empty")

    header = struct.pack(
        HEADER_FORMAT, b"AURC", 36, len(payload),
        LOAD_ADDR, LOAD_ADDR, 0, 0, 0, 0
    )
    output.write_bytes(header + payload)
    print(f"Built {output} ({len(header) + len(payload):,} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
