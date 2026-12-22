"""Decode the versioned, newline-delimited USB capture records."""
import re

HEADER = ("kind", "host_utc", "device_us", "sequence", "rate_kbps", "id_hex",
          "extended", "rtr", "dlc", "data_hex", "usb_dropped", "rx_missed",
          "rx_overrun", "bus_errors", "driver_error", "queue_depth", "note")

def number(value, maximum=2**64-1):
    if not value.isdecimal() or int(value) > maximum:
        raise ValueError("invalid number")
    return int(value)

def decode(line, host, notes):
    p = line.strip().split(",")
    row = dict.fromkeys(HEADER, "")
    row["host_utc"] = host
    if p[0] == "F" and len(p) == 8:
        _, us, seq, rate, ident, flags, dlc, data = p
        flags, dlc, rate = number(flags, 3), number(dlc, 8), number(rate, 500)
        if rate not in (125, 500) or not re.fullmatch(r"[0-9A-F]{1,8}", ident):
            raise ValueError("invalid CAN ID or rate")
        if int(ident, 16) > (0x1fffffff if flags & 1 else 0x7ff):
            raise ValueError("invalid CAN ID")
        if not re.fullmatch(r"[0-9A-F]*", data) or len(data) != (0 if flags & 2 else dlc*2):
            raise ValueError("invalid payload")
        row.update(kind="frame", device_us=number(us), sequence=number(seq, 0xffffffff),
                   rate_kbps=rate, id_hex=ident.zfill(8 if flags & 1 else 3),
                   extended=flags & 1, rtr=(flags >> 1) & 1, dlc=dlc, data_hex=data)
    elif p[0] == "S" and len(p) == 10:
        keys = ("device_us", "sequence", "rate_kbps", "usb_dropped", "rx_missed",
                "rx_overrun", "bus_errors", "driver_error", "queue_depth")
        row.update(kind="status", **{k: int(v) if k == "driver_error" else number(v)
                                    for k, v in zip(keys, p[1:])})
        if row["rate_kbps"] not in (0, 125, 500):
            raise ValueError("invalid rate")
    elif p[0] in ("D", "R") and len(p) == 6:
        labels = ("REC", "TEC", "edges", "RX") if p[0] == "D" else ("samples", "2us", "8us", "short")
        row.update(kind="diagnostic", device_us=number(p[1]), note=" ".join(f"{k}={int(v)}" for k,v in zip(labels,p[2:])))
    elif p[0] == "M" and len(p) == 3:
        token = number(p[2], 0xffffffff)
        row.update(kind="marker", device_us=number(p[1]), note=notes.pop(token, f"Marker {token}"))
    else:
        raise ValueError("unknown record")
    return row
