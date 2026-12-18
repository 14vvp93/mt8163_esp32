"""Device-clock anchored, passive, repeated experiment wizard."""
from collections import Counter
import time
import uuid
from math import isfinite
from numeric_discovery import NumericWindow, fit_numeric
from signal_explorer import Window, compare

# Stationary tests only; short/pulsed and numerical tests need different analysis.
# IDs match docs/test_matrix.csv. Each test has explicit A/B instructions.
TESTS = {
    "M01": (125,"Driver door","Close driver door","Open driver door"),
    "M02": (125,"Front passenger door","Close passenger door","Open passenger door"),
    "M03": (125,"Rear left door","Close rear left door","Open rear left door"),
    "M04": (125,"Rear right door","Close rear right door","Open rear right door"),
    "M05": (125,"Trunk","Close trunk","Open trunk"),
    "M06": (125,"Parking lights","Turn parking lights off","Turn parking lights on"),
    "M07": (125,"Low beam","Turn low beam off","Turn low beam on"),
    "M08": (125,"High beam","Turn high beam off","Turn high beam on"),
    "M20": (125,"A/C request","Turn A/C request off","Turn A/C request on"),
    "M21": (125,"Recirculation","Turn recirculation off","Turn recirculation on"),
    "M22": (125,"Defrost request","Turn defrost request off","Turn defrost request on"),
}
# Repeat the same experiment on either bus only with explicit physical selection.
NUMERIC_TESTS={
    "N01":("Coolant temperature","°C"),
    "N02":("Engine RPM","rpm"),
    "N03":("Ambient temperature","°C"),
    "N04":("Board voltage","V"),
}
WINDOW_US=2_000_000
REPEATS=5

def transition(window_a, window_b):
    return {(key,byte,bit,a,b) for key,byte,bit,a,b,_,_ in compare(window_a,window_b)}

def inverse_candidates(a,b,c):
    forward=transition(a,b)
    reverse=transition(b,c)
    return {x for x in forward if (*x[:3],x[4],x[3]) in reverse}

def noisy_bits(window):
    result=set()
    for key,obs in window.rows.items():
        for i in range(key[3]):
            for bit in range(8):
                if obs.varying & (1 << (8*(key[3]-1-i)+bit)):
                    result.add((key,i,bit))
    return result

def rank_candidates(cycles, control, noise=()):
    excluded={x[:3] for x in control}|set(noise)
    hits=Counter(x for cycle in cycles for x in cycle if x[:3] not in excluded)
    rows=[]
    for (key,byte,bit,a,b),count in sorted(hits.items(),key=lambda item:(-item[1],item[0])):
        rate,ident,ext,dlc=key
        rows.append(dict(rate_kbps=rate,id_hex=ident,extended=ext,dlc=dlc,byte=byte,bit=bit,
                         before=a,after=b,hits=count,cycles=len(cycles),
                         status="observed_candidate" if count==len(cycles) and len(cycles)>=REPEATS else "candidate"))
    return rows

class Wizard:
    def __init__(self,emit,mark,record,clock=time.monotonic):
        self.emit,self.mark,self.record,self.clock=emit,mark,record,clock
        self.active=False
        self.rate=0
        self.health=None
        self.status_at=None
        self.max_us=None
        self.expected=None
        self.window=None
        self.deadline=None
        self.start_us=None
        self.end_us=None
        self.last_result=None

    def status(self,row):
        rate=row["rate_kbps"]
        health=(row["usb_dropped"],row["rx_missed"],row["rx_overrun"],row["bus_errors"],row["driver_error"])
        if self.active and (rate!=self.rate or health!=self.health):
            self.cancel("Bus, loss or error counters changed. Repeat from the beginning.")
        self.rate,self.health,self.status_at=rate,health,self.clock()
        # A status at/after end and a later frame watermark prove the received
        # FIFO stream crossed the window boundary. No claim of physical edge time.
        if self.active and self.window is not None and self.end_us is not None:
            if (row["device_us"]>=self.end_us and self.max_us is not None
                    and self.max_us>=self.end_us):
                self.finish_window()

    def start(self,test_id,rate,tolerance=None):
        if self.active: return
        if (test_id not in TESTS and test_id not in NUMERIC_TESTS or rate not in (125,500) or self.rate!=rate
                or self.health is None or self.health[-1]!=0 or self.status_at is None
                or self.clock()-self.status_at>3):
            self.emit(dict(state="error",message="Start CAN on the selected physical bus; wait for a clean status."))
            return
        self.numeric=test_id in NUMERIC_TESTS
        if self.numeric and (not isinstance(tolerance,(int,float)) or not isfinite(tolerance) or tolerance<=0):
            self.emit(dict(state="error",message="Enter a positive reference uncertainty/tolerance."))
            return
        self.active=True
        self.last_result=None
        self.test_id=test_id
        self.run=uuid.uuid4().hex[:12]
        self.test=TESTS.get(test_id)
        self.tolerance=tolerance
        self.references=[]
        self.numeric_windows=[]
        self.reference=None
        self.index=0
        self.cycle=0
        self.control_a=None
        self.control=set()
        self.noise=set()
        self.a=self.b=None
        self.results=[]
        self.window_spans=[]
        self.expected=self.window=self.deadline=None
        self.max_us=None
        self.record("wizard_start",dict(run=self.run,test=test_id,rate=rate,repeats=4 if self.numeric else REPEATS,
                                        mode="numeric" if self.numeric else "stable",tolerance=self.tolerance,
                                        window_us=WINDOW_US,health=self.health))
        self.prompt()

    def phase(self):
        if self.numeric: return "holdout" if self.index==3 else "calibration"
        if self.index==0: return "control_a"
        if self.index==1: return "control_b"
        return ("baseline","action","reverse")[(self.index-2)%3]

    def prompt(self):
        phase=self.phase()
        if self.numeric:
            name,unit=NUMERIC_TESTS[self.test_id]
            self.emit(dict(state="prompt",mode="numeric",test=self.test_id,run=self.run,phase=phase,label=name,
                message=f"Hold a stable {name} state. Enter measured reference ({unit}) — point {self.index+1}/4 ({phase}).",
                cycle=self.index,total=4))
            return
        action=self.test[3] if phase=="action" else self.test[2]
        if phase=="control_b":
            action="Do not change anything. Keep the same initial state."
        self.emit(dict(state="prompt",test=self.test_id,run=self.run,phase=phase,
                       label=self.test[1],message=action,cycle=self.index if self.numeric else self.cycle,total=4 if self.numeric else REPEATS))

    def step(self,reference=None):
        if not self.active or self.expected is not None or self.window is not None:
            return
        if self.numeric:
            if not isinstance(reference,(int,float)) or not isfinite(reference) or reference in self.references:
                self.emit(dict(state="notice",message="Enter a finite reference value different from previous points."))
                return
            self.reference=reference
        self.expected=f"WIZARD {self.run} {self.index} {self.phase()}"
        self.deadline=self.clock()+10
        self.window=NumericWindow() if self.numeric else Window()
        self.start_us=self.end_us=None
        self.mark(self.expected)
        self.emit(dict(state="collecting",message="Hold this state until the capture finishes.",
                       phase=self.phase(),cycle=self.index if self.numeric else self.cycle,total=4 if self.numeric else REPEATS))

    def marker(self,row):
        if not self.active or row["note"]!=self.expected or self.start_us is not None:
            return
        self.start_us=row["device_us"]
        self.end_us=self.start_us+WINDOW_US
        self.record("wizard_window_start",dict(run=self.run,index=self.index,phase=self.phase(),
                                               begin_us=self.start_us,end_us=self.end_us))

    def frame(self,row):
        if not self.active:
            return
        if row["rate_kbps"]!=self.rate:
            self.cancel("Frame bus changed during experiment.")
            return
        us=row["device_us"]
        if self.max_us is not None and us<self.max_us:
            self.cancel("Device clock reset or out-of-order frame.")
            return
        self.max_us=us
        if self.window is None or self.start_us is None or not self.start_us<=us<self.end_us or row["rtr"]:
            return
        key=(row["rate_kbps"],row["id_hex"],row["extended"],row["dlc"])
        self.window.add(key,bytes.fromhex(row["data_hex"]))

    def finish_window(self):
        window=self.window
        if window.overflow or not any(x.count>=3 for x in window.rows.values()):
            self.cancel("Insufficient samples or frame table overflow. Repeat the test.")
            return
        phase=self.phase()
        info=dict(run=self.run,index=self.index,phase=phase,begin_us=self.start_us,
                  end_us=self.end_us,frame_types=len(window.rows),
                  frames=sum(x.count for x in window.rows.values()))
        if self.numeric:
            info["reference"]=self.reference
        self.window_spans.append(info)
        self.record("wizard_window_end",info)
        self.window=self.expected=self.deadline=None
        self.start_us=self.end_us=None
        if self.numeric:
            self.numeric_windows.append(window)
            self.references.append(self.reference)
            self.index+=1
            if self.index==4:
                candidates=fit_numeric(self.numeric_windows,self.references,self.tolerance)
                report=dict(run=self.run,test=self.test_id,rate=self.rate,mode="numeric",
                            references=self.references,tolerance=self.tolerance,windows=self.window_spans,
                            candidates=candidates,confidence="candidate affine fits; separate validation needed")
                self.last_result=report
                self.record("wizard_result",report)
                self.active=False
                self.emit(dict(state="done",mode="numeric",message=f"{len(candidates)} fits passed tolerance and held-out point. Independent validation still required.",
                               report=report,cycle=4,total=4))
            else:
                self.prompt()
            return
        if phase=="control_a":
            self.control_a=window
        elif phase=="control_b":
            self.control=transition(self.control_a,window)
            self.noise=noisy_bits(self.control_a)|noisy_bits(window)
            self.control_a=None
        elif phase=="baseline":
            self.a=window
        elif phase=="action":
            self.b=window
        else:
            self.results.append(inverse_candidates(self.a,self.b,window))
            self.a=self.b=None
            self.cycle+=1
            self.record("wizard_cycle",dict(run=self.run,cycle=self.cycle,hits=len(self.results[-1])))
        self.index+=1
        if self.cycle>=REPEATS:
            ranked=rank_candidates(self.results,self.control,self.noise)
            report=dict(run=self.run,test=self.test_id,rate=self.rate,cycles=self.cycle,
                        control_changes=len(self.control),windows=self.window_spans,
                        candidates=ranked,confidence="observed only; independent session still required")
            self.last_result=report
            self.record("wizard_result",report)
            self.active=False
            self.emit(dict(state="done",message=f"Completed {self.cycle} cycles. {len(ranked)} candidates; repeat in another session.",
                           report=report,cycle=self.cycle,total=REPEATS))
        else:
            self.prompt()

    def tick(self):
        if self.active and self.deadline is not None and self.clock()>=self.deadline:
            self.cancel("Timed out waiting for marker, CAN frames or loss/status confirmation.")

    def cancel(self,reason="Cancelled by operator."):
        if not self.active:
            return
        self.record("wizard_cancel",dict(run=self.run,test=self.test_id,reason=reason,
                                         completed_cycles=self.index if self.numeric else self.cycle,windows=self.window_spans))
        self.active=False
        self.window=self.expected=self.deadline=None
        self.emit(dict(state="error",message=reason,cycle=self.index if self.numeric else self.cycle,total=4 if self.numeric else REPEATS))
