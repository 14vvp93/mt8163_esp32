import unittest
from research_wizard import Wizard, inverse_candidates, rank_candidates, WINDOW_US, REPEATS
from signal_explorer import Window

KEY=(125,"433",0,2)

def window(a,b=0):
    w=Window()
    for x in (b,b^1,b): w.add(KEY,bytes([a,x]))
    return w

class WizardTest(unittest.TestCase):
    def test_reverse_and_controls(self):
        hits=inverse_candidates(window(0),window(128),window(0))
        self.assertEqual(hits,{(KEY,0,7,0,1)})
        self.assertFalse(inverse_candidates(window(0),window(128),window(128)))
        self.assertEqual(rank_candidates([hits]*5, hits),[])
        self.assertEqual(rank_candidates([hits]*5,set())[0]["hits"],5)
        self.assertEqual(rank_candidates([hits,set()],set())[0]["status"],"candidate")

    def make(self):
        self.events,self.marks,self.records=[],[],[]
        self.now=0
        w=Wizard(self.events.append,self.marks.append,lambda k,v:self.records.append((k,v)),lambda:self.now)
        self.status=dict(rate_kbps=125,usb_dropped=0,rx_missed=0,rx_overrun=0,
                         bus_errors=0,driver_error=0,device_us=0)
        w.status(self.status)
        return w

    def capture(self,w,start,a):
        w.step()
        w.marker(dict(note="unrelated",device_us=start-1))
        self.assertIsNone(w.start_us)
        w.marker(dict(note=self.marks[-1],device_us=start))
        for us,val in ((start-1,255),(start,a),(start+1,a),(start+2,a),(start+WINDOW_US,0)):
            w.frame(dict(rate_kbps=125,device_us=us,rtr=0,id_hex="433",extended=0,dlc=2,data_hex=f"{val:02X}00"))
        self.assertIsNotNone(w.window) # wait for status confirmation
        w.status(dict(self.status,device_us=start+WINDOW_US+1))
    def test_full_sequence(self):
        w=self.make()
        w.start("M01",125)
        start=100
        for a in [0,0]+[0,128,0]*REPEATS:
            self.capture(w,start,a)
            start+=WINDOW_US+100
        self.assertFalse(w.active)
        r=w.last_result
        self.assertEqual(r["cycles"],REPEATS)
        self.assertEqual(len(r["windows"]),17)
        self.assertEqual(r["candidates"][0]["bit"],7)
        self.assertEqual(r["candidates"][0]["hits"],5)
        self.assertEqual(self.events[-1]["state"],"done")

    def test_cancel_on_loss(self):
        w=self.make()
        w.start("M01",125)
        w.step()
        w.status(dict(self.status,rx_overrun=1))
        self.assertFalse(w.active)
        self.assertEqual(self.records[-1][0],"wizard_cancel")
        self.assertIsNone(w.last_result)

    def test_deadline_wrong_bus_and_double_step(self):
        w=self.make()
        w.start("M01",500)
        self.assertFalse(w.active)
        w.start("M01",125)
        w.step()
        w.step()
        self.assertEqual(len(self.marks),1)
        self.now=11
        w.tick()
        self.assertFalse(w.active)

    def test_stale_status(self):
        w=self.make()
        self.now=4
        w.start("M01",125)
        self.assertFalse(w.active)

    def test_no_samples(self):
        w=self.make()
        w.start("M01",125)
        w.step()
        w.marker(dict(note=self.marks[-1],device_us=100))
        w.frame(dict(rate_kbps=125,device_us=100+WINDOW_US,rtr=0,id_hex="433",extended=0,dlc=1,data_hex="00"))
        w.status(dict(self.status,device_us=100+WINDOW_US+1))
        self.assertFalse(w.active)
        self.assertIsNone(w.last_result)

if __name__=="__main__":
    unittest.main()
