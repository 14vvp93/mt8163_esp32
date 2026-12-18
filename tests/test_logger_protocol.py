import unittest
from logger_protocol import decode

class ProtocolTest(unittest.TestCase):
    def test_frame(self):
        r=decode("F,100,29,125,2A1,0,3,ABCDEF","host",{})
        self.assertEqual((r["sequence"],r["id_hex"],r["data_hex"]),(29,"2A1","ABCDEF"))
    def test_extended_rtr(self):
        r=decode("F,101,30,500,1ABCDEF,3,8,","host",{})
        self.assertEqual((r["extended"],r["rtr"],r["data_hex"]),(1,1,""))
    def test_marker_and_status(self):
        notes={1:"door open"}
        self.assertEqual(decode("M,10,1","host",notes)["note"],"door open")
        self.assertFalse(notes)
        self.assertEqual(decode("S,10,40,125,2,3,4,5,0,0","host",{})["usb_dropped"],2)
    def test_bad(self):
        for line in ("F,1,2,125,800,0,1,AA","F,1,2,125,1,0,1,","F,1,2,125,1,0,1,ZZ","garbage"):
            with self.assertRaises(ValueError):
                decode(line,"host",{})
if __name__=="__main__":
    unittest.main()
