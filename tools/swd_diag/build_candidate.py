"""Offline application image builder; never accesses a serial port."""
import argparse
import hashlib
import struct
from pathlib import Path
from restore_raise import image_bytes

START = 0x2800
END = 0x1F800
BASE = 0x08000000

def build(stock, app):
    if len(stock) != 0x20000:
        raise ValueError("Invalid stock size")
    if not 8 <= len(app) <= END - START:
        raise ValueError("Invalid application size")
    sp, reset = struct.unpack_from("<II", app)
    if not (0x20000000 < sp <= 0x20008000 and sp % 8 == 0):
        raise ValueError("Invalid initial stack pointer")
    if not (reset & 1 and BASE + START <= (reset & ~1) < BASE + START + len(app)):
        raise ValueError("Invalid reset vector")
    return stock[:START] + app.ljust(END - START, b"\xff") + stock[END:]

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("stock", type=Path)
    p.add_argument("application", type=Path)
    p.add_argument("output", type=Path)
    args = p.parse_args()
    data = build(image_bytes(args.stock), args.application.read_bytes())
    with args.output.open("xb") as out:
        out.write(data)
    print("SIZE:", len(data))
    print("SHA256:", hashlib.sha256(data).hexdigest())
    print("OFFLINE CANDIDATE ONLY; compatibility not established")

if __name__ == "__main__":
    main()
