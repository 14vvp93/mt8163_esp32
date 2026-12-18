"""Passive Mazda BK candidate map and two-window stable-bit comparison."""
from dataclasses import dataclass
import time

SOURCE = "mt8163_canbus/docs/research/can/"
# Only candidate definitions from prior BK work, never confirmed on this car.
def known_signals(frame):
    rate, ident, ext, dlc = frame
    if ext or rate not in (125, 500):
        return ()
    if ident == "201" and dlc == 8:
        return (("Engine RPM", 0, 2, 1, 0, "rpm", "scale unverified"),
                ("Vehicle speed", 4, 2, .01, 0, "km/h", "scale unverified"))
    if ident == "420" and dlc == 8:
        return (("Coolant temperature", 0, 1, 1, -40, "°C", "candidate formula"),)
    if ident == "433" and dlc == 8:
        return (("Door-related bit", 0, 1, 1, 0, "", "mask 80; door identity unknown"),)
    if ident == "265" and rate == 125 and dlc == 2:
        return (("Left indicator phase", 0, 1, 1, 0, "", "mask 20; candidate"),)
    return ()

def decode_candidates(key, data):
    result=[]
    for name, start, length, factor, offset, unit, evidence in known_signals(key):
        raw=int.from_bytes(data[start:start+length], "big")
        if name == "Door-related bit":
            value=str(int(bool(raw & 0x80)))
        elif name == "Left indicator phase":
            value=str(int(bool(raw & 0x20)))
        else:
            value=f"{raw*factor+offset:g} {unit}".strip()
        result.append((name,value,evidence))
    return result

@dataclass
class Observation:
    count: int
    first: bytes
    last: bytes
    varying: int

class Window:
    def __init__(self):
        self.rows={}
        self.overflow=0
    def add(self,key,data):
        row=self.rows.get(key)
        if row:
            row.count+=1
            row.last=data
            row.varying |= int.from_bytes(row.first,"big") ^ int.from_bytes(data,"big")
        elif len(self.rows)<2048:
            self.rows[key]=Observation(1,data,data,0)
        else:
            self.overflow+=1

def compare(before, after):
    """Bit differs between windows and is stable inside *both* sampled windows."""
    result=[]
    for key,a in before.rows.items():
        b=after.rows.get(key)
        if not b or min(a.count,b.count)<3:
            continue
        mask=(int.from_bytes(a.first,"big") ^ int.from_bytes(b.first,"big")) & ~(a.varying | b.varying)
        for i in range(key[3]):
            byte_mask=(mask >> (8*(key[3]-1-i))) & 255
            for bit in range(8):
                if byte_mask & (1 << bit):
                    result.append((key,i,bit,(a.first[i]>>bit)&1,(b.first[i]>>bit)&1,a.count,b.count))
    return sorted(result)

class ExplorerModel:
    def __init__(self):
        self.reset()
    def reset(self):
        self.latest={}
        self.window=None
        self.kind=None
        self.baseline=None
        self.overflow=0
        self.started=None
        self.deadline=0
        self.rate=0
        self.session_fault=False
        self.loss=None
    def invalidate(self):
        self.window=None
        self.baseline=None
        self.kind=None
        self.session_fault=True
    def status(self,row):
        rate=row["rate_kbps"]
        loss=(row["usb_dropped"],row["rx_missed"],row["rx_overrun"])
        if self.rate != rate:
            self.invalidate()
            self.latest.clear()
        elif self.loss is not None and loss != self.loss:
            self.invalidate()
        self.loss=loss
        self.rate=rate
    def begin(self,kind):
        if not self.rate:
            return "Start CAN first."
        if kind=="compare" and self.baseline is None:
            return "Capture a baseline first."
        self.kind=kind
        self.window=Window()
        self.started=None
        self.deadline=time.monotonic()+6
        self.session_fault=False
        if kind=="baseline":
            self.baseline=None
        return None
    def frame(self,row):
        if row["rtr"]:
            return
        key=(row["rate_kbps"],row["id_hex"],row["extended"],row["dlc"])
        if key[0]!=self.rate:
            return
        data=bytes.fromhex(row["data_hex"])
        if key not in self.latest and len(self.latest)>=2048:
            self.overflow+=1
            return
        self.latest[key]=(time.monotonic(),data)
        if self.window is None:
            return
        us=row["device_us"]
        if self.started is None:
            self.started=us
        if us<self.started:
            self.invalidate()
            return
        if us-self.started>=2000000:
            window=self.window
            kind=self.kind
            self.window=None
            self.kind=None
            if kind=="baseline":
                self.baseline=window
                return ("baseline",f"Baseline: {len(window.rows)} frame types, {sum(x.count for x in window.rows.values())} frames.")
            return ("compare",compare(self.baseline,window))
        self.window.add(key,data)
    def snapshot(self):
        now=time.monotonic()
        known=[]
        raw=[]
        for key,(stamp,data) in sorted(self.latest.items()):
            if now-stamp>3:
                continue
            raw.append((key,data.hex(" ").upper()))
            known.extend((key, name, value,evidence) for name,value,evidence in decode_candidates(key,data))
        return (known,raw)
