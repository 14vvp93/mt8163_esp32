import tkinter as tk
from tkinter import ttk
from research_wizard import TESTS, NUMERIC_TESTS, REPEATS

class WizardView:
    def __init__(self,root,send,rate):
        self.send,self.rate=send,rate
        self.win=tk.Toplevel(root)
        self.win.title("Mazda BK — Test Wizard")
        self.win.geometry("850x525")
        self.win.minsize(650,450)
        self.win.protocol("WM_DELETE_WINDOW",self.hide)
        self.status=tk.StringVar(value="Connect and start CAN, park safely, then select an experiment.")
        self.action=tk.StringVar(value="Select a test")
        self.test=tk.StringVar()
        self.active=False
        self.numeric=False
        self.reference=tk.StringVar()
        self.tolerance=tk.StringVar()
        panel=ttk.Frame(self.win,padding=15)
        panel.pack(fill="both",expand=True)
        self.options={f"{key} — {v[1]}":key for key,v in TESTS.items()}
        self.options.update({f"{key} — {v[0]} (numeric)":key for key,v in NUMERIC_TESTS.items()})
        self.selector=ttk.Combobox(panel,textvariable=self.test,values=list(self.options),state="readonly")
        self.selector.current(0)
        self.selector.pack(fill="x")
        values=ttk.Frame(panel)
        values.pack(fill="x",pady=5)
        ttk.Label(values,text="Numeric only: reference").pack(side="left")
        ttk.Entry(values,textvariable=self.reference,width=9).pack(side="left",padx=5)
        ttk.Label(values,text="Tolerance (same unit)").pack(side="left")
        ttk.Entry(values,textvariable=self.tolerance,width=9).pack(side="left",padx=5)
        controls=ttk.Frame(panel)
        controls.pack(fill="x",pady=8)
        self.start=ttk.Button(controls,text="Start experiment",command=self.begin)
        self.start.pack(side="left")
        self.next=ttk.Button(controls,text="State ready — capture",command=self.step,state="disabled")
        self.next.pack(side="left",padx=8)
        self.cancel=ttk.Button(controls,text="Cancel",command=lambda:self.send("WIZARD_CANCEL"),state="disabled")
        self.cancel.pack(side="left")
        ttk.Label(panel,textvariable=self.action,font=("TkDefaultFont",15,"bold"),wraplength=760).pack(anchor="w",pady=8)
        self.progress=ttk.Progressbar(panel,maximum=REPEATS,mode="determinate")
        self.progress.pack(fill="x")
        ttk.Label(panel,textvariable=self.status,wraplength=760).pack(anchor="w",pady=8)
        columns=("Bus","CAN ID","Format","DLC","Byte","Bit","A","B","Hits")
        table=ttk.Frame(panel)
        table.pack(fill="both",expand=True)
        self.tree=ttk.Treeview(table,columns=columns,show="headings")
        for col in columns:
            self.tree.heading(col,text=col)
            self.tree.column(col,width=75,anchor="center")
        scroll=ttk.Scrollbar(table,orient="vertical",command=self.tree.yview)
        self.tree.configure(yscrollcommand=scroll.set)
        self.tree.pack(side="left",fill="both",expand=True)
        scroll.pack(side="right",fill="y")
    def show(self):
        self.win.deiconify()
        self.win.lift()
    def hide(self):
        if self.active:
            self.send("WIZARD_CANCEL")
        self.win.withdraw()
    def begin(self):
        if self.tree.get_children(): self.tree.delete(*self.tree.get_children())
        self.progress["value"]=0
        test=self.options[self.test.get()]
        self.numeric=test in NUMERIC_TESTS
        self.layout_columns(self.numeric)
        try:
            tolerance=float(self.tolerance.get().replace(",", ".")) if self.numeric else None
        except ValueError:
            self.status.set("Enter the numeric tolerance in the reference unit.")
            return
        if not self.send("WIZARD_START",(test,int(self.rate()),tolerance)):
            self.status.set("Connect and start CAN first.")
        else:
            self.start.configure(state="disabled")
            self.selector.configure(state="disabled")
            self.status.set("Waiting for capture status…")
    def step(self):
        reference=None
        if self.numeric:
            try:
                reference=float(self.reference.get().replace(",","."))
            except ValueError:
                self.status.set("Enter an independent measured reference.")
                return
        if self.send("WIZARD_STEP",reference):
            self.next.configure(state="disabled")
    def layout_columns(self,numeric):
        columns=("Bus","CAN ID","Format","DLC","Byte","Width","Endian/sign","Factor","Offset","Holdout error") if numeric else ("Bus","CAN ID","Format","DLC","Byte","Bit","A","B","Hits")
        self.tree.configure(columns=columns)
        for col in columns:
            self.tree.heading(col,text=col)
            self.tree.column(col,width=75,anchor="center")
    def update(self,event):
        state=event["state"]
        if state=="notice":
            self.next.configure(state="normal")
            self.status.set(event["message"])
            return
        self.progress["maximum"]=event.get("total",REPEATS)
        self.active=state in ("prompt","collecting")
        self.selector.configure(state="disabled" if self.active else "readonly")
        self.start.configure(state="disabled" if self.active else "normal")
        self.cancel.configure(state="normal" if self.active else "disabled")
        self.next.configure(state="normal" if state=="prompt" else "disabled")
        self.status.set(event["message"] if state!="prompt" else
                        "Perform the action, keep the state steady, then press State ready — capture.")
        self.action.set(event["message"] if state=="prompt" else
                        "Capturing…" if state=="collecting" else "Results" if state=="done" else "Experiment stopped")
        self.progress["value"]=event.get("cycle",0)
        if state=="done":
            for item in event["report"]["candidates"][:1000]:
                if event["report"].get("mode")=="numeric":
                    self.tree.insert("","end",values=(item["rate_kbps"],item["id_hex"],"EXT" if item["extended"] else "STD",
                        item["dlc"],item["byte"],item["width"],item["endian"]+("/S" if item["signed"] else "/U"),
                        f"{item['factor']:.6g}",f"{item['offset']:.6g}",f"{item['holdout_error']:.4g}"))
                    continue
                self.tree.insert("","end",values=(item["rate_kbps"],item["id_hex"],
                    "EXT" if item["extended"] else "STD",item["dlc"],item["byte"],item["bit"],
                    item["before"],item["after"],f"{item['hits']}/{item['cycles']}"))
