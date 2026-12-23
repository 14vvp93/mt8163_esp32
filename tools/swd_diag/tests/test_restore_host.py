import importlib.util
import pathlib
import tempfile
import unittest
from unittest.mock import Mock, patch
import hashlib
import sys
import struct
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import build_candidate as c

spec=importlib.util.spec_from_file_location("restore_raise",pathlib.Path(__file__).resolve().parent.parent/"restore_raise.py")
r=importlib.util.module_from_spec(spec)
spec.loader.exec_module(r)

class TestRestoreHost(unittest.TestCase):
    def test_image_pin(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d)/"fake.bin"
            p.write_bytes(bytes(r.SIZE))
            with self.assertRaises(ValueError): r.image_bytes(p)
            saved=r.SHA
            try:
                r.SHA=hashlib.sha256(p.read_bytes()).hexdigest()
                self.assertEqual(len(r.image_bytes(p)),r.SIZE)
                p.write_bytes(bytes(r.SIZE-1))
                with self.assertRaises(ValueError): r.image_bytes(p)
            finally:
                r.SHA=saved

    def test_upload(self):
        serial=Mock()
        serial.write.side_effect=lambda b:len(b)
        serial.readline.side_effect=[b"RECOVERY READY\n"]+[f"RECOVERY RECEIVED={off}\n".encode() for off in range(1024,r.SIZE+1,1024)]+[b"RECOVERY IMAGE VERIFIED\n"]
        log=Mock()
        data=bytes(range(256))*(r.SIZE//256)
        with patch.object(r.time,'sleep') as sleep:
            r.upload(serial,log,data)
        writes=[c.args[0] for c in serial.write.call_args_list]
        self.assertEqual(writes[0],b'RECOVERY LOAD\n')
        self.assertEqual(len(writes),1+r.SIZE//64)
        self.assertTrue(all(len(b)==64 for b in writes[1:]))
        self.assertEqual(b''.join(writes[1:]),data)
        self.assertEqual(sleep.call_count,r.SIZE//64)
        serial.readline.side_effect=[b"RECOVERY LOAD STOP: SHA256 mismatch\n"]
        with self.assertRaises(RuntimeError):r.expect(serial,log,"RECOVERY IMAGE VERIFIED",1)

class TestProgramHost(unittest.TestCase):
    def test_candidate_upload(self):
        port=Mock()
        port.write.side_effect=lambda b:len(b)
        port.readline.side_effect=[b"PROGRAM READY\n"]+[f"PROGRAM RECEIVED={off}\n".encode() for off in range(1024,r.SIZE+1,1024)]+[b"PROGRAM IMAGE VERIFIED\n"]
        data=bytes(r.SIZE)
        with patch.object(r.time,"sleep"):
            r.upload(port,Mock(),data,candidate=True)
        writes=[call.args[0] for call in port.write.call_args_list]
        self.assertEqual(writes[0],("PROGRAM LOAD "+hashlib.sha256(data).hexdigest()+"\n").encode())
        self.assertEqual(b"".join(writes[1:]),data)
        self.assertNotIn(b"PROGRAM WRITE\n",writes)

    def test_program_requires_full_readback(self):
        port=Mock()
        port.readline.side_effect=[b"PROGRAM DONE; pins high impedance\n"]
        with self.assertRaises(RuntimeError):
            r.execute(port,Mock(),"program")
        port.write.assert_called_once_with(b"PROGRAM WRITE\n")

    def test_program_rejects_upload_error(self):
        port=Mock()
        port.readline.return_value=b"PROGRAM STOP: image validation failed\n"
        with self.assertRaises(RuntimeError):
            r.expect(port,Mock(),"PROGRAM IMAGE VERIFIED",1)

class TestCandidate(unittest.TestCase):
    def test_layout(self):
        stock = bytes(range(256)) * 512
        app = struct.pack("<II", 0x20008000, 0x08002809) + b"\x00\xbf"
        image = c.build(stock, app)
        self.assertEqual(len(image), 0x20000)
        self.assertEqual(image[:c.START], stock[:c.START])
        self.assertEqual(image[c.END:], stock[c.END:])
        self.assertEqual(image[c.START:c.START+len(app)], app)
        self.assertEqual(image[c.START+len(app):c.END], b"\xff"*(c.END-c.START-len(app)))
        self.assertEqual(len(c.build(stock, app.ljust(c.END-c.START,b"\xff"))), 0x20000)

    def test_rejections(self):
        stock = bytes(0x20000)
        valid = struct.pack("<II", 0x20008000, 0x08002809) + b"\x00\xbf"
        for app in (b"", bytes(7), valid.ljust(c.END-c.START+1,b"\xff"),
                    struct.pack("<II",0x20008004,0x08002809)+b"xx",
                    struct.pack("<II",0x20008000,0x08002808)+b"xx",
                    struct.pack("<II",0x20008000,0x0801f801)+b"xx"):
            with self.subTest(size=len(app)), self.assertRaises(ValueError):
                c.build(stock,app)
        with self.assertRaises(ValueError):
            c.build(stock[:-1],valid)

if __name__=="__main__":
    unittest.main()
