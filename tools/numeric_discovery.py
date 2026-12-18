"""Fit tentative affine CAN decoders from independently measured reference plateaus."""
from statistics import median
from math import isfinite
from signal_explorer import Window

class NumericWindow(Window):
    def __init__(self):
        super().__init__()
        self.samples={}
        self.total=0
    def add(self,key,data):
        if self.total>=32768:
            self.overflow+=1
            return
        super().add(key,data)
        if key in self.rows:
            self.samples.setdefault(key,[]).append(data)
            self.total+=1

def fit_numeric(windows, references, tolerance):
    """3 training plateaus + 1 held-out point, byte-aligned signed/unsigned 8/16-bit."""
    if len(windows)!=4 or len(references)!=4 or not isfinite(tolerance) or tolerance<=0:
        raise ValueError("Four reference windows and positive tolerance required")
    if any(not isfinite(v) for v in references) or len(set(references))!=4:
        raise ValueError("Reference values must be finite and distinct")
    result=[]
    common=set(windows[0].samples)
    for window in windows[1:]:
        common.intersection_update(window.samples)
    for key in sorted(common):
        groups=[w.samples[key] for w in windows]
        if min(map(len,groups))<3: continue
        for width in (1,2):
            for offset in range(key[3]-width+1):
                for endian in (("big",) if width==1 else ("big","little")):
                    for signed in (False,True):
                        values=[[int.from_bytes(data[offset:offset+width],endian,signed=signed) for data in group] for group in groups]
                        raw=[median(x) for x in values]
                        if len(set(raw))!=4: continue
                        avg_x=sum(raw[:3])/3
                        avg_y=sum(references[:3])/3
                        variance=sum((x-avg_x)**2 for x in raw[:3])
                        if not variance: continue
                        factor=sum((x-avg_x)*(y-avg_y) for x,y in zip(raw[:3],references[:3]))/variance
                        intercept=avg_y-factor*avg_x
                        if not factor: continue
                        predicted=[x*factor+intercept for x in raw]
                        error=[abs(a-b) for a,b in zip(predicted,references)]
                        spread=max(max(abs(x-m) for x in group)*abs(factor) for group,m in zip(values,raw))
                        if max(error)>tolerance or spread>tolerance: continue
                        rate,ident,ext,dlc=key
                        result.append(dict(rate_kbps=rate,id_hex=ident,extended=ext,dlc=dlc,
                            byte=offset,width=width,endian=endian,signed=signed,factor=factor,
                            offset=intercept,raw=raw,predicted=predicted,training_max=max(error[:3]),
                            holdout_error=error[3],max_plateau_deviation=spread,
                            status="numeric_candidate"))
    return sorted(result,key=lambda r:(round(r["holdout_error"],9),round(r["training_max"],9),round(r["max_plateau_deviation"],9),r["width"],
                                        r["rate_kbps"],r["id_hex"],r["byte"],r["width"]))
