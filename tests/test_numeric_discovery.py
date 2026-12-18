import unittest
from numeric_discovery import NumericWindow, fit_numeric
from research_wizard import Wizard, WINDOW_US

class NumericTest(unittest.TestCase):
    def test_fit_and_holdout(self):
        windows=[]
        for raw in (60,80,120,150):
            w=NumericWindow()
            for _ in range(5): w.add((125,"420",0,2),bytes([raw,1]))
            windows.append(w)
        result=fit_numeric(windows,[20,40,80,110],.1)
        self.assertTrue(any(r["byte"]==0 and r["width"]==1 and not r["signed"] and abs(r["factor"]-1)<1e-9 and abs(r["offset"]+40)<1e-9 for r in result))
        self.assertFalse(fit_numeric(windows,[20,40,80,120],.1))
    def test_numeric_full_flow(self):
        events,marks,records=[],[],[]
        w=Wizard(events.append,marks.append,lambda k,v:records.append((k,v)),lambda:0)
        status=dict(rate_kbps=125,usb_dropped=0,rx_missed=0,rx_overrun=0,bus_errors=0,driver_error=0,device_us=0)
        w.status(status)
        w.start("N01",125,.1)
        start=100
        for raw in (60,80,120,150):
            w.step(raw-40)
            w.marker(dict(note=marks[-1],device_us=start))
            for us in (start,start+1,start+2,start+WINDOW_US):
                w.frame(dict(rate_kbps=125,device_us=us,rtr=0,id_hex="420",extended=0,dlc=1,data_hex=f"{raw:02X}"))
            w.status(dict(status,device_us=start+WINDOW_US+1))
            start+=WINDOW_US+100
        self.assertFalse(w.active)
        self.assertEqual(w.last_result["mode"],"numeric")
        self.assertTrue(w.last_result["candidates"])
    def test_distinct_refs(self):
        with self.assertRaises(ValueError): fit_numeric([NumericWindow()]*4,[1,1,3,4],1)

if __name__=="__main__":
    unittest.main()
