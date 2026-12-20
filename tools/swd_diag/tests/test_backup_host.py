import sys
from pathlib import Path
import struct
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from backup_raise import Block, verify, BLOCK, BASE, SIZE, DONE, STOP

class TestBackupHost(unittest.TestCase):
    def block(self, words=256, bad_crc=False):
        p=Block(0)
        self.assertIsNone(p.add("BACKUP_BLOCK=0x08000000"))
        payload=bytes(range(256))*4
        for i in range(words):
            w,=struct.unpack_from("<I",payload,4*i)
            self.assertIsNone(p.add(f"BACKUP_WORD=0x{w:08x}"))
        if words==256:
            p.add(f"BACKUP_CRC=0x{zlib.crc32(payload)^int(bad_crc):08x}")
        return p,payload

    def test_block(self):
        p, data=self.block()
        self.assertEqual(p.add(DONE), data)
        for n,bad in [(255,False),(256,True)]:
            p,_=self.block(n,bad)
            with self.assertRaises(RuntimeError): p.add(DONE)
        for line in ["BACKUP_BLOCK=0x08000400","BACKUP_WORD=0x00000000",STOP]:
            with self.assertRaises(RuntimeError): Block(0).add(line)

    def test_cleanup_failure(self):
        p=Block(0)
        self.assertIsNone(p.add("ERROR BACKUP_READ FAULT"))
        self.assertIsNone(p.add("BACKUP_CLEANUP_FAILED"))
        with self.assertRaisesRegex(RuntimeError,"BACKUP_CLEANUP_FAILED"): p.add(STOP)

    def test_full(self):
        a=bytearray(b"\xff"*SIZE)
        for offset in [0,0x2800]:
            struct.pack_into("<II", a, offset, 0x20001000, BASE+offset+0x101)
        tag=b"MZD-RZ-05-0112-N12"
        a[0x4001:0x4001+len(tag)]=tag
        self.assertEqual(len(verify(a,a)),64)
        for bad in [a[:-1],bytes(SIZE),a[:-1]+b"\0"]:
            with self.assertRaises(ValueError): verify(a,bad)
        a[0x4001]=0
        with self.assertRaises(ValueError): verify(a,a)

if __name__=="__main__":
    unittest.main()
