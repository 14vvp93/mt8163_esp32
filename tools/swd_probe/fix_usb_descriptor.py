"""Keep Espressif JTAG descriptors intact; SWD must use CMSIS-DAP v2 USB codes."""
import pathlib
import sys

OLD = "#define EUB_VENDORD_IFACE_SUBCLASS  0xFF\n#define EUB_VENDORD_IFACE_PROTOCOL  0x01"
NEW = """#if CONFIG_DEBUG_PROBE_IFACE_SWD
#define EUB_VENDORD_IFACE_SUBCLASS  0x00
#define EUB_VENDORD_IFACE_PROTOCOL  0x00
#else
#define EUB_VENDORD_IFACE_SUBCLASS  0xFF
#define EUB_VENDORD_IFACE_PROTOCOL  0x01
#endif"""
EXPECTED = bytes.fromhex("09 04 02 00 02 ff 00 00 05")
LEGACY = bytes.fromhex("09 04 02 00 02 ff ff 01 05")

def patch(root):
    path = root / "main" / "eub_vendord.h"
    text = path.read_text()
    if text.count(OLD) != 1 or text.count("#include <stddef.h>") != 1:
        raise SystemExit("Unexpected upstream descriptor; refusing patch")
    path.write_text(text.replace(OLD, NEW).replace("#include <stddef.h>", '#include <stddef.h>\n#include "sdkconfig.h"'))
    print("CMSIS-DAP v2 USB subclass/protocol fixed")

def verify(path):
    binary = path.read_bytes()
    if binary.count(EXPECTED) != 1 or LEGACY in binary:
        raise SystemExit("CMSIS-DAP v2 USB descriptor verification failed")
    print("Verified USB interface 2: class ff, subclass 00, protocol 00")

if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--verify":
        verify(pathlib.Path(sys.argv[2]))
    elif len(sys.argv) == 2:
        patch(pathlib.Path(sys.argv[1]))
    else:
        raise SystemExit("Usage: fix_usb_descriptor.py UPSTREAM | --verify APP.bin")
