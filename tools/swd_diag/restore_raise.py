"""N32G432 stock-only recovery host for the owner's verified V0112 image."""
import argparse
import hashlib
from pathlib import Path
import time

SHA = "e04e37d908134553b905fc105344be117a23f454343e9d4c8a9415711b9bd9c0"
SIZE = 128 * 1024
DONE = "RECOVERY DONE; pins high impedance"


def image_bytes(path):
    data = Path(path).read_bytes()
    if len(data) != SIZE or hashlib.sha256(data).hexdigest() != SHA:
        raise ValueError("Only the exact verified V0112 full backup is accepted")
    return data


def line(port, log):
    raw = port.readline()
    if not raw:
        return ""
    value = raw.decode("ascii", errors="strict").strip()
    log.write(value + "\n")
    log.flush()
    return value


def command(port, log, value):
    log.write("> " + value + "\n")
    log.flush()
    port.write((value + "\n").encode("ascii"))
    port.flush()


def expect(port, log, expected, timeout):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        value = line(port,log)
        if value == expected:
            return
        if value.startswith(("RECOVERY LOAD STOP","PROGRAM STOP")):
            raise RuntimeError(value)
    raise TimeoutError("Missing response: " + expected)


def upload(port, log, data, candidate=False):
    prefix = "PROGRAM" if candidate else "RECOVERY"
    command(port,log,"PROGRAM LOAD "+hashlib.sha256(data).hexdigest() if candidate else "RECOVERY LOAD")
    expect(port,log,prefix+" READY",10)
    for offset in range(0,SIZE,1024):
        block = data[offset:offset+1024]
        for pos in range(0,len(block),64):
            chunk=block[pos:pos+64]
            if port.write(chunk) != len(chunk):
                raise RuntimeError("Incomplete ESP upload")
            port.flush()
            time.sleep(0.02)
        expect(port,log,f"{prefix} RECEIVED={offset+1024}",15)
    expect(port,log,prefix+" IMAGE VERIFIED",10)


def execute(port,log,mode):
    command(port,log,"PROGRAM WRITE" if mode=="program" else "RECOVERY " + mode.upper())
    deadline = time.monotonic() + 3600
    saw_match = False
    saw_cycle = False
    pages = set()
    readbacks = set()
    while time.monotonic() < deadline:
        value = line(port,log)
        if value:
            if not value.startswith("DPIDR") and not value.startswith("AP0"):
                print(value,flush=True)
            if value.startswith("RECOVERY_PAGE_VERIFIED="):
                pages.add(int(value.split("=")[1],16))
            if value.startswith("RECOVERY_READBACK="):
                readbacks.add(int(value.split("=")[1],16))
            saw_match |= value == "RECOVERY_FULL_IMAGE_MATCH"
            saw_cycle |= value == "RECOVERY_POWER_CYCLE_REQUIRED"
        if value == ("PROGRAM DONE; pins high impedance" if mode=="program" else DONE):
            if mode=="unlock" and not saw_cycle:
                raise RuntimeError("Unlock did not report option verification")
            if mode in ("restore","program") and (not saw_match or pages!=set(range(0x08000000,0x08020000,2048))
                                    or pages!=readbacks):
                raise RuntimeError("Incomplete full-image verification")
            return
        if value.startswith(("RECOVERY STOP","PROGRAM STOP")):
            raise RuntimeError("Recovery stopped; inspect log before changing target power")
    raise TimeoutError("Recovery timed out; retain the log and do not assume success")


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("port")
    p.add_argument("mode", choices=["info","upload","unlock","restore","program-upload","program"])
    p.add_argument("--image", type=Path)
    p.add_argument("--candidate", type=Path)
    p.add_argument("--log", type=Path, default=None)
    args=p.parse_args()
    data=None
    candidate=None
    if args.mode!="info":
        if args.image is None:
            p.error("--image required")
        data=image_bytes(args.image)
        if args.mode in ("program","program-upload"):
            if args.candidate is None:
                p.error("--candidate required")
            candidate=args.candidate.read_bytes()
            if len(candidate)!=SIZE or candidate==data or candidate[:0x2800]!=data[:0x2800] or candidate[0x1F800:]!=data[0x1F800:]:
                raise ValueError("Invalid candidate size or protected regions")
            phrase="PROGRAM RAISE" if args.mode=="program" else None
        elif args.mode=="upload":
            phrase=None
        elif args.mode=="unlock":
            print("Unlock changes option bytes. Power-cycle after success will mass-erase Raise.")
            phrase="ERASE RAISE V0112"
        else:
            print("Restore programs the exact V0112 backup onto an RDP0 N32G432. Core stays halted.")
            phrase="RESTORE RAISE V0112"
        if phrase and input("Type "+phrase+" to proceed: ").strip()!=phrase:
            print("Cancelled. No target operations.");return
    import serial
    path=args.log or Path("recovery-"+args.mode+".log")
    with serial.Serial(args.port,115200,timeout=1,write_timeout=10) as port, path.open("x",encoding="ascii") as log:
        time.sleep(2)
        port.reset_input_buffer()
        command(port,log,"HELP")
        deadline=time.monotonic()+5
        while time.monotonic()<deadline:
            banner=line(port,log)
            if banner.startswith("SWD-DIAG v14 ") or (candidate is None and banner.startswith("SWD-DIAG v13 ")):
                break
        else:
            raise RuntimeError("Compatible ESP32 SWD-DIAG required")
        if data is not None:
            upload(port,log,data)
        if candidate is not None:
            upload(port,log,candidate,candidate=True)
        if args.mode not in ("upload","program-upload"):
            execute(port,log,args.mode)
        else:
            print("UPLOAD VERIFIED; no target write command sent")
    print("Recovery stage complete. Read log:",path)
    if args.mode in ("unlock","restore","program"):
        print("Disconnect SWD and power-cycle Raise before the next stage. RDP is not re-enabled automatically.")


if __name__=="__main__":
    main()
