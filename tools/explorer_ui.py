import tkinter as tk
from tkinter import ttk

class ExplorerView:
    def __init__(self,root,send):
        self.send=send
        self.win=tk.Toplevel(root)
        self.win.title("Mazda BK — Signal Explorer")
        self.win.geometry("1000x560")
        self.win.protocol("WM_DELETE_WINDOW",self.win.withdraw)
        self.status=tk.StringVar(value="Connect, then start CAN.")
        self.action=tk.StringVar()
        bar=ttk.Frame(self.win,padding=10)
        bar.pack(fill="x")
        ttk.Label(bar,text="Action:").pack(side="left")
        ttk.Entry(bar,textvariable=self.action,width=30).pack(side="left",padx=5)
        for title,command in (("1. Baseline","BASELINE"),("2. Compare new state","COMPARE")):
            ttk.Button(bar,text=title,command=lambda c=command:self.send(c,self.action.get())).pack(side="left",padx=4)
        ttk.Label(self.win,textvariable=self.status,wraplength=950).pack(anchor="w",padx=10)
        self.tabs=ttk.Notebook(self.win)
        self.tabs.pack(fill="both",expand=True,padx=10,pady=10)
        self.known=self.table("Known candidates",("Bus","ID","Signal","Value","Evidence"),(70,70,170,100,290))
        self.raw=self.table("All CAN frames",("Bus","ID","Format","DLC","Payload"),(80,100,100,70,320))
        self.changes=self.table("Changed stable bits",("Bus","ID","Format","DLC","Byte","Bit","Before","After","Samples"),(70,70,70,55,60,50,60,60,100))
        self.rows={}
        self.confirm=ttk.Button(self.win,text="Save selected observation",command=self.save,state="disabled")
        self.confirm.pack(anchor="e",padx=10,pady=(0,10))
        self.changes.bind("<<TreeviewSelect>>",lambda _:self.confirm.configure(state="normal" if self.changes.selection() else "disabled"))
    def table(self,title,columns,widths):
        tab=ttk.Frame(self.tabs)
        self.tabs.add(tab,text=title)
        tree=ttk.Treeview(tab,columns=columns,show="headings",selectmode="browse")
        for col,w in zip(columns,widths):
            tree.heading(col,text=col)
            tree.column(col,width=w,anchor="w")
        scroll=ttk.Scrollbar(tab,orient="vertical",command=tree.yview)
        tree.configure(yscrollcommand=scroll.set)
        tree.pack(side="left",fill="both",expand=True)
        scroll.pack(side="right",fill="y")
        return tree
    def show(self):
        self.win.deiconify()
        self.win.lift()
    def update(self,snapshot):
        if not self.win.winfo_viewable():
            return
        known,raw=snapshot
        for tree,items in ((self.known,[(k[0],k[1],n,v,e) for k,n,v,e in known]),
                           (self.raw,[(k[0],k[1],"EXT" if k[2] else "STD",k[3],val) for k,val in raw])):
            children=tree.get_children()
            for i,row in enumerate(items):
                if i<len(children):
                    if tuple(map(str,tree.item(children[i],"values")))!=tuple(map(str,row)):
                        tree.item(children[i],values=row)
                else:
                    tree.insert("","end",values=row)
            if len(children)>len(items):
                tree.delete(*children[len(items):])
    def invalidate(self,message):
        self.status.set(message)
        if self.changes.get_children(): self.changes.delete(*self.changes.get_children())
        self.rows.clear()
        self.confirm.configure(state="disabled")
    def result(self,data):
        kind,value=data
        if kind!="compare":
            self.status.set(value)
            return
        self.rows.clear()
        self.changes.delete(*self.changes.get_children())
        self.confirm.configure(state="disabled")
        for item in value[:1000]:
            key,i,b,old,new,n1,n2=item
            rid=self.changes.insert("","end",values=(key[0],key[1],"EXT" if key[2] else "STD",key[3],i,b,old,new,f"{n1}/{n2}"))
            self.rows[rid]=item
        self.tabs.select(2)
        self.status.set(f"{len(value)} stable-bit candidates (showing up to 1000). Repeat the action in both directions; a changed bit is not proof of identity.")
    def save(self):
        selection=self.changes.selection()
        label=self.action.get().strip()
        if not selection or not label:
            self.status.set("Select a bit and enter an action label.")
            return
        item=self.rows.get(selection[0])
        if item:
            key,i,b,old,new,_,_=item
            self.send("OBSERVATION",f"{label} | {key[0]} kbit/s ID {key[1]} {'EXT' if key[2] else 'STD'} DLC {key[3]} byte {i} bit {b}: {old}->{new}")
            self.status.set("Observation sent to the CSV log; not a globally verified mapping.")
