import importlib.util
import pathlib
import tempfile
import unittest
from unittest.mock import Mock, patch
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

if __name__=="__main__":
    unittest.main()
