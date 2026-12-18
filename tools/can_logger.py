"""Mazda CAN USB logger — Windows GUI (also runs on Linux/macOS with Tk)."""
import csv
import datetime
import json
import queue
import threading
import time
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
import serial
from serial.tools import list_ports
from logger_protocol import HEADER, decode
from signal_explorer import ExplorerModel
from explorer_ui import ExplorerView
from research_wizard import Wizard
from wizard_ui import WizardView

def utc():
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="milliseconds")

class Logger:
    def __init__(self, root):
        self.root = root
        self.events = queue.Queue()
        self.commands = queue.Queue()
        self.thread = None
        self.port = tk.StringVar()
        self.rate = tk.StringVar(value="125")
        self.note = tk.StringVar()
        self.state = tk.StringVar(value="Disconnected")
        self.stats = tk.StringVar(value="Frames: 0")
        self.path = tk.StringVar(value="Select a CSV file when connecting.")
        self.stopping = False
        self.explorer = None
        self.wizard = None
        root.title("Mazda CAN Logger")
        root.geometry("560x420")
        root.minsize(510, 320)
        frame = ttk.Frame(root, padding=18)
        frame.pack(fill="both", expand=True)
        frame.columnconfigure(1, weight=1)
        ttk.Label(frame, text="USB port").grid(row=0, column=0, sticky="w")
        self.ports = ttk.Combobox(frame, textvariable=self.port, state="readonly")
        self.ports.grid(row=0, column=1, sticky="ew", padx=8)
        ttk.Button(frame, text="Refresh", command=self.refresh).grid(row=0, column=2)
        self.connect_button = ttk.Button(frame, text="Connect and save CSV", command=self.connect)
        self.connect_button.grid(row=1, column=0, columnspan=3, sticky="ew", pady=10)
        ttk.Label(frame, textvariable=self.path, wraplength=480).grid(row=2, column=0, columnspan=3, sticky="w")
        ttk.Label(frame, text="Physical bus").grid(row=3, column=0, sticky="w", pady=12)
        ttk.Combobox(frame, textvariable=self.rate, values=("125", "500"), state="readonly", width=8).grid(row=3, column=1, sticky="w", padx=8)
        actions = ttk.Frame(frame)
        actions.grid(row=4, column=0, columnspan=3, sticky="ew")
        self.start_button = ttk.Button(actions, text="Start CAN", command=lambda: self.send("START "+self.rate.get()), state="disabled")
        self.start_button.pack(side="left", expand=True, fill="x")
        self.stop_button = ttk.Button(actions, text="Stop CAN", command=lambda: self.send("STOP"), state="disabled")
        self.stop_button.pack(side="left", expand=True, fill="x", padx=6)
        ttk.Label(frame, text="Test marker").grid(row=5, column=0, sticky="w", pady=12)
        entry = ttk.Entry(frame, textvariable=self.note)
        entry.grid(row=5, column=1, sticky="ew", padx=8)
        entry.bind("<Return>", lambda _: self.marker())
        self.mark_button = ttk.Button(frame, text="Mark", command=self.marker, state="disabled")
        self.mark_button.grid(row=5, column=2)
        ttk.Label(frame, textvariable=self.state, wraplength=490).grid(row=6, column=0, columnspan=3, sticky="w")
        ttk.Label(frame, textvariable=self.stats, wraplength=490).grid(row=7, column=0, columnspan=3, sticky="w", pady=8)
        ttk.Button(frame, text="Signal Explorer", command=self.open_explorer).grid(row=8,column=0,columnspan=3,sticky="ew",pady=5)
        ttk.Button(frame, text="Test Wizard", command=self.open_wizard).grid(row=9,column=0,columnspan=3,sticky="ew",pady=5)
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.refresh()
        root.after(100, self.poll)

    def open_explorer(self):
        if self.explorer is None:
            self.explorer = ExplorerView(self.root,self.send)
        self.explorer.show()

    def open_wizard(self):
        if self.wizard is None:
            self.wizard = WizardView(self.root,self.send,self.rate.get)
        self.wizard.show()

    def refresh(self):
        ports = [p.device for p in list_ports.comports()]
        self.ports["values"] = ports
        if self.port.get() not in ports:
            self.port.set(ports[0] if ports else "")

    def controls(self, enabled):
        for button in (self.start_button, self.stop_button, self.mark_button):
            button.configure(state="normal" if enabled else "disabled")

    def connect(self):
        if self.thread:
            self.disconnect()
            return
        if not self.port.get():
            messagebox.showinfo("USB", "Select the ESP32 USB port.")
            return
        path = filedialog.asksaveasfilename(defaultextension=".csv", filetypes=[("CSV", "*.csv")],
                                            initialfile="mazda-"+datetime.datetime.now().strftime("%Y%m%d-%H%M%S")+".csv")
        if not path:
            return
        self.path.set(path)
        self.commands = queue.Queue()
        self.stopping = False
        self.connect_button.configure(text="Disconnect")
        self.state.set("Connecting; waiting for USB protocol…")
        self.stats.set("Frames: 0")
        if self.explorer:
            self.explorer.invalidate("Connect, then start CAN.")
        self.thread = threading.Thread(target=self.worker, args=(self.port.get(), path), daemon=True)
        self.thread.start()

    def send(self, command, note=None):
        if self.thread and not self.stopping:
            self.commands.put((command, note))
            return True
        return False

    def marker(self):
        note = self.note.get().strip()
        if note and self.thread:
            self.send("MARK", note)
            self.note.set("")

    def disconnect(self):
        if not self.stopping:
            self.stopping = True
            self.controls(False)
            self.state.set("Stopping CAN and draining USB…")
            self.commands.put(("DISCONNECT", None))

    def close(self):
        if not self.thread:
            self.root.destroy()
            return
        self.disconnect()
        self.root.after(100, self.close)

    def poll(self):
        try:
            while True:
                kind, data = self.events.get_nowait()
                if kind == "ready":
                    self.state.set("Connected — choose the actual physical bus.")
                    self.controls(not self.stopping)
                elif kind == "stats":
                    self.stats.set(data)
                elif kind == "explorer_snapshot" and self.explorer:
                    self.explorer.update(data)
                elif kind == "explorer_result" and self.explorer:
                    self.explorer.result(data)
                elif kind == "explorer_invalid" and self.explorer:
                    self.explorer.invalidate(data)
                elif kind == "wizard" and self.wizard:
                    self.wizard.update(data)
                elif kind == "done":
                    self.thread = None
                    self.controls(False)
                    self.connect_button.configure(text="Connect and save CSV")
                    self.state.set(data)
                    if self.wizard and self.wizard.active:
                        self.wizard.update(dict(state="error",message="Disconnected. Incomplete experiment."))
                    if self.explorer:
                        self.explorer.invalidate("Disconnected; start a new baseline after reconnect.")
                        self.explorer.update(([],[]))
        except queue.Empty:
            pass
        self.root.after(100, self.poll)

    def worker(self, port, path):
        result = "Disconnected; CSV saved."
        notes, token = {}, 0
        frames = bad = gaps = 0
        previous = None
        previous_us = None
        device = None
        buffer = bytearray()
        closing = False
        deadline = 0
        last_report = time.monotonic()
        ready = False
        explorer=ExplorerModel()
        last_snapshot=0
        def invalidate(reason):
            if explorer.window is not None or explorer.baseline is not None:
                self.events.put(("explorer_invalid",reason))
            explorer.invalidate()
        try:
            with open(path, "w", newline="", encoding="utf-8") as file, serial.Serial(
                    port, 115200, timeout=.1, write_timeout=1) as device:
                writer = csv.DictWriter(file, fieldnames=HEADER)
                writer.writeheader()
                def event(kind, note):
                    writer.writerow(dict(kind=kind, host_utc=utc(), note=note))
                def mark_for_wizard(note):
                    nonlocal token
                    token += 1
                    notes[token]=note
                    device.write(f"MARK {token}\n".encode())
                    event("marker_requested",note)
                def record_wizard(kind, payload):
                    event(kind,json.dumps(payload,ensure_ascii=False,separators=(",",":")))
                    file.flush()
                wizard=Wizard(lambda data:self.events.put(("wizard",data)),mark_for_wizard,record_wizard)
                device.write(b"\nLOG\n")
                handshake = time.monotonic()+5
                while True:
                    while not self.commands.empty():
                        command, note = self.commands.get_nowait()
                        if command == "DISCONNECT":
                            wizard.cancel("Disconnected by operator.")
                            device.write(b"STOP\n")
                            closing, deadline = True, time.monotonic()+4
                        elif command=="WIZARD_START":
                            test_id,rate,tolerance=note
                            wizard.start(test_id,rate,tolerance)
                        elif command=="WIZARD_STEP":
                            wizard.step(note)
                        elif command=="WIZARD_CANCEL":
                            wizard.cancel()
                        elif command in ("BASELINE","COMPARE"):
                            if wizard.active:
                                self.events.put(("explorer_result",("message","Test Wizard is active; finish or cancel first.")))
                                continue
                            error=explorer.begin(command.lower())
                            message=error or ("Collecting 2 seconds of device-time data. Keep the state unchanged.")
                            self.events.put(("explorer_result",("message",message)) if error else ("explorer_invalid",message))
                            if not error:
                                event("explorer_"+command.lower(),note or "")
                        elif command == "OBSERVATION":
                            event("observation",note or "")
                            file.flush()
                            self.events.put(("explorer_result",("message","Observation saved to CSV.")))
                        elif command == "MARK":
                            token += 1
                            notes[token] = note
                            device.write(f"MARK {token}\n".encode())
                            event("marker_requested", note)
                        else:
                            if command.startswith("START") or command == "STOP":
                                wizard.cancel("CAN session changed.")
                                invalidate("CAN session changed; take a new baseline.")
                            device.write((command+"\n").encode())
                            event("command", command)
                    buffer.extend(device.read(min(65536, max(1, device.in_waiting))))
                    while (pos := buffer.find(b"\n")) >= 0:
                        raw = bytes(buffer[:pos])
                        del buffer[:pos+1]
                        try:
                            row = decode(raw.decode("ascii"), utc(), notes)
                        except (ValueError, UnicodeError):
                            bad += 1
                            invalidate("Invalid USB record; take a new baseline.")
                            wizard.cancel("Invalid USB record.")
                            continue
                        writer.writerow(row)
                        if row["kind"]=="marker":
                            wizard.marker(row)
                        if row["kind"] == "frame":
                            seq, us = row["sequence"], row["device_us"]
                            if previous is not None:
                                if us < previous_us:
                                    event("warning", "Device timestamp reset; new capture segment")
                                    invalidate("Device reset; take a new baseline.")
                                    wizard.cancel("Device reset.")
                                    explorer.latest.clear()
                                else:
                                    delta = (seq-previous) & 0xffffffff
                                    if 1 < delta < 0x80000000:
                                        gaps += delta-1
                                        invalidate("USB sequence gap; take a new baseline.")
                                        wizard.cancel("USB sequence gap.")
                                    elif delta!=1:
                                        wizard.cancel("Unexpected USB frame sequence.")
                            previous, previous_us = seq, us
                            frames += 1
                            wizard.frame(row)
                            match=explorer.frame(row)
                            if match:
                                self.events.put(("explorer_result",match))
                                if match[0]=="compare":
                                    event("explorer_result",f"{len(match[1])} stable-bit candidates; raw frames preserved")
                                else:
                                    event("explorer_result",match[1])
                        if row["kind"] == "status":
                            wizard.status(row)
                            old_rate,old_loss=explorer.rate,explorer.loss
                            explorer.status(row)
                            if old_rate!=explorer.rate or (old_loss is not None and old_loss!=explorer.loss):
                                self.events.put(("explorer_invalid","Bus or loss counters changed; take a new baseline."))
                            if not ready:
                                ready = True
                                self.events.put(("ready", None))
                            self.events.put(("stats", f"Frames: {frames:,} | gaps: {gaps:,} | invalid: {bad:,} | USB loss: {row['usb_dropped']} | RX missed: {row['rx_missed']} | overrun: {row['rx_overrun']} | bus: {row['rate_kbps']} | error: {row['driver_error']}"))
                            if closing and row["rate_kbps"] == 0 and row["queue_depth"] == 0:
                                device.write(b"END\n")
                                event("end", "CAN stopped; USB queue drained")
                                for note in notes.values():
                                    event("warning", "Marker not acknowledged: "+note)
                                return
                    if len(buffer) > 65536:
                        buffer.clear()
                        bad += 1
                        wizard.cancel("USB line buffer overflow.")
                    now = time.monotonic()
                    wizard.tick()
                    if explorer.window is not None and now>=explorer.deadline:
                        invalidate("Not enough CAN traffic to complete window; retry.")
                    if now-last_snapshot>=1:
                        self.events.put(("explorer_snapshot",explorer.snapshot()))
                        last_snapshot=now
                    if not ready and now >= handshake:
                        raise RuntimeError("No compatible firmware response; check port and firmware.")
                    if closing and now >= deadline:
                        event("warning", "Stop/drain not confirmed; capture may be incomplete.")
                        device.write(b"END\n")
                        result = "Disconnected; final drain not confirmed."
                        break
                    if now-last_report >= 1:
                        file.flush()
                        last_report = now
        except Exception as exc:
            result = "Error: "+str(exc)
        finally:
            self.events.put(("done", result))

if __name__ == "__main__":
    root = tk.Tk()
    Logger(root)
    root.mainloop()
