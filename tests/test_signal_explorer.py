import unittest
from signal_explorer import Window, compare, decode_candidates, ExplorerModel

class ExplorerTest(unittest.TestCase):
    def test_compare_stable_bits(self):
        a,b=Window(),Window()
        key=(125,"433",0,2)
        for value in (0,1,0): a.add(key,bytes([0,value]))
        for value in (1,2,1): b.add(key,bytes([128,value]))
        self.assertEqual(compare(a,b),[(key,0,7,0,1,3,3)])
    def test_unknown_counts_and_bus(self):
        a,b=Window(),Window()
        for _ in range(3):
            a.add((125,"123",0,1),b"\0")
            b.add((500,"123",0,1),b"\1")
        self.assertEqual(compare(a,b),[])
    def test_candidate_decoder(self):
        self.assertEqual(decode_candidates((125,"420",0,8),bytes([130])+bytes(7))[0][1],"90 °C")
        self.assertEqual(decode_candidates((125,"433",0,8),bytes([128])+bytes(7))[0][1],"1")
        self.assertEqual(decode_candidates((125,"420",1,8),bytes(8)),[])
    def test_loss_invalidates(self):
        model=ExplorerModel()
        row=dict(rate_kbps=125,usb_dropped=0,rx_missed=0,rx_overrun=0)
        model.status(row)
        self.assertIsNone(model.begin("baseline"))
        model.baseline=Window()
        row["usb_dropped"]=1
        model.status(row)
        self.assertIsNone(model.baseline)
        self.assertIsNone(model.window)
    def test_device_time_window(self):
        model=ExplorerModel()
        model.status(dict(rate_kbps=125,usb_dropped=0,rx_missed=0,rx_overrun=0))
        model.begin("baseline")
        row=dict(rtr=0,rate_kbps=125,id_hex="433",extended=0,dlc=1,data_hex="00")
        for us in (1,100,200,2000001):
            result=model.frame(dict(row,device_us=us))
        self.assertEqual(result[0],"baseline")
        self.assertEqual(model.baseline.rows[(125,"433",0,1)].count,3)
if __name__=="__main__":
    unittest.main()
