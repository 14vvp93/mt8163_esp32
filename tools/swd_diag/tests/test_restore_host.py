import importlib.util
import pathlib
import tempfile
import unittest
from unittest.mock import Mock
import hashlib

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
        r.upload(serial,log,bytes(r.SIZE))
        self.assertEqual(serial.write.call_count,129)
        serial.readline.side_effect=[b"RECOVERY LOAD STOP: SHA256 mismatch\n"]
        with self.assertRaises(RuntimeError):r.expect(serial,log,"RECOVERY IMAGE VERIFIED",1)

if __name__=="__main__":
    unittest.main()
