"""Save two verified copies of an owned Raise over the ESP32 SWD v11 probe."""
import argparse
import hashlib
from pathlib import Path
import re
import struct
import time
import zlib

BASE = 0x08000000
SIZE = 128 * 1024
BLOCK = 1024
DONE = "DUMP DONE; pins high impedance"
STOP = "DUMP STOP; pins high impedance"
LINE = re.compile(r"(BACKUP_BLOCK|BACKUP_WORD|BACKUP_CRC)=0x([0-9A-Fa-f]{8})")


class Block:
    def __init__(self, offset):
        self.address = BASE + offset
        self.header = False
        self.data = bytearray()
        self.crc = None
        self.error = None

    def add(self, line):
        if line == STOP:
            raise RuntimeError(self.error or line)
        if line.startswith("ERROR ") or line.startswith("BACKUP_CLEANUP"):
            self.error = line
            return None
        if line == DONE:
            if self.error:
                raise RuntimeError(self.error)
            if not self.header or len(self.data) != BLOCK or self.crc is None:
                raise RuntimeError("Incomplete block")
            if zlib.crc32(self.data) != self.crc:
                raise RuntimeError("Block CRC mismatch")
            return bytes(self.data)
        match = LINE.fullmatch(line)
        if not match:
            return None
        name, value = match[1], int(match[2], 16)
        if name == "BACKUP_BLOCK":
            if self.header or self.data or value != self.address:
                raise RuntimeError("Unexpected block address")
            self.header = True
        elif name == "BACKUP_WORD":
            if not self.header or self.crc is not None or len(self.data) >= BLOCK:
                raise RuntimeError("Unexpected word")
            self.data.extend(struct.pack("<I", value))
        else:
            if len(self.data) != BLOCK or self.crc is not None:
                raise RuntimeError("Unexpected CRC")
            self.crc = value
        return None


def read_block(port, log, offset, slow=False):
    parser = Block(offset)
    command = ("DUMPSLOW" if slow else "DUMP") + f" {offset:04x}"
    log.write("> " + command + "\n")
    log.flush()
    port.write((command + "\n").encode("ascii"))
    deadline = time.monotonic() + 150
    while time.monotonic() < deadline:
        raw = port.readline()
        if raw:
            line = raw.decode("ascii", errors="strict").strip()
            log.write(line + "\n")
            result = parser.add(line)
            if result is not None:
                log.flush()
                return result
    raise TimeoutError("No complete block before timeout")


def read_pass(port, log, directory, index, slow):
    partial = directory / f"pass{index}.partial"
    with partial.open("xb") as out:
        for offset in range(0, SIZE, BLOCK):
            out.write(read_block(port, log, offset, slow))
            out.flush()
            if offset == 0 or (offset + BLOCK) % 8192 == 0:
                print(f"Pass {index}: {offset + BLOCK}/{SIZE} bytes", flush=True)
    dest = directory / f"pass{index}.bin"
    partial.rename(dest)
    return dest.read_bytes()


def verify(a, b):
    if len(a) != SIZE or len(b) != SIZE or a != b:
        raise ValueError("Passes are different or incomplete; inspect files")
    for start, end in ((0, 0x2800), (0x2800, SIZE)):
        sp, pc = struct.unpack_from("<II", a, start)
        if not (0x20000000 < sp <= 0x20008000 and sp % 4 == 0 and
                pc & 1 and BASE + start <= (pc & ~1) < BASE + end):
            raise ValueError(f"Invalid vector table at {BASE + start:08x}")
    if b"MZD-RZ-05-0112-N12" not in a:
        raise ValueError("Expected V0112 identifier absent; retain the passes for review")
    return hashlib.sha256(a).hexdigest()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("port", help="ESP32 USB serial port, e.g. COM8")
    p.add_argument("--output", type=Path, default=Path("raise-backup"))
    p.add_argument("--slow", action="store_true", help="Use previously proven 50-us half-period")
    args = p.parse_args()
    import serial
    args.output.mkdir(parents=True)
    with serial.Serial(args.port, 115200, timeout=1, write_timeout=5) as port, \
         (args.output / "session.log").open("x", encoding="ascii") as log:
        time.sleep(2)
        port.reset_input_buffer()
        port.write(b"HELP\n")
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            raw = port.readline()
            if raw.startswith((b"SWD-DIAG v11 ",b"SWD-DIAG v12 ")):
                break
        else:
            raise RuntimeError("Install ESP32 probe v11 or v12 first")
        a = read_pass(port, log, args.output, 1, args.slow)
        b = read_pass(port, log, args.output, 2, args.slow)
    digest = verify(a,b)
    with (args.output / "full-flash-128k.bin").open("xb") as out:
        out.write(a)
    (args.output / "SHA256SUMS.txt").write_text(digest + "  full-flash-128k.bin\n", encoding="ascii")
    print("Both passes match. SHA256:", digest)
    print(args.output.resolve())


if __name__ == "__main__":
    main()
