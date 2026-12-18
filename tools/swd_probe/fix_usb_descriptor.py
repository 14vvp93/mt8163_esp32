"""Keep Espressif JTAG descriptors intact; SWD must use CMSIS-DAP v2 USB codes."""
import pathlib
import sys

OLD = "EUB_VENDORD_IFACE_SUBCLASS, EUB_VENDORD_IFACE_PROTOCOL, _stridx"
NEW = "RAISE_USB_SUBCLASS, RAISE_USB_PROTOCOL, _stridx"
MARKER = "#define TUD_VENDOR_EUB_DESCRIPTOR("
CONFIG = """#if CONFIG_DEBUG_PROBE_IFACE_SWD
#define RAISE_USB_SUBCLASS 0x00
#define RAISE_USB_PROTOCOL 0x00
#else
#define RAISE_USB_SUBCLASS EUB_VENDORD_IFACE_SUBCLASS
#define RAISE_USB_PROTOCOL EUB_VENDORD_IFACE_PROTOCOL
#endif

"""
EXPECTED = bytes.fromhex("09 04 02 00 02 ff 00 00 05")
LEGACY = bytes.fromhex("09 04 02 00 02 ff ff 01 05")

def patch(root):
    path = root / "main" / "main.c"
    text = path.read_text()
    if text.count(OLD) != 1 or text.count(MARKER) != 1:
        raise SystemExit("Unexpected upstream descriptor; refusing patch")
    path.write_text(text.replace(OLD, NEW).replace(MARKER, CONFIG + MARKER))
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
