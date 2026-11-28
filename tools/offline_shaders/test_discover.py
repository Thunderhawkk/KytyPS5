import tempfile
import unittest
import struct
from pathlib import Path
from collections import defaultdict
from discover import decode_footer,decode_header,scan_file,journal_blocks,sha

def fake_hash(data):
    return int.from_bytes(bytes.fromhex(sha(data))[:8],"little")
class Hash:
    def __call__(self,b):return fake_hash(b)
    def hex(self,b):return f"{self(b):016x}"
def fixture():
    code=struct.pack("<4I",0xbf810000,0,0,0)
    meta=b"sl00"+bytes(12)
    footer=struct.pack("<8s10I",b"barefoot",0,0,1,len(code),0,len(meta),0,0,0,0)
    binary=code+meta+footer
    header=bytearray(128)
    header[:8]=b"1234\x18\0\0\0"
    struct.pack_into("<5I",header,64,len(header),len(binary),0,14,0)
    struct.pack_into("<3H3B",header,84,0,0,0,0,0,1)
    struct.pack_into("<q",header,32,64) # one SH register at header+96
    struct.pack_into("<II",header,96,519,64)
    return binary+header,len(code)+len(meta),len(binary)
class DiscoveryTests(unittest.TestCase):
    def test_footer_and_header(self):
        b,at,whole=fixture()
        d=decode_footer(b,at)
        self.assertEqual(d["offset"],0);self.assertEqual(d["program_bytes"],16)
        h,why=decode_header(b,at+48,whole)
        self.assertIsNone(why);self.assertEqual(h["shader_type"],"CS")
        self.assertEqual(h["shader_registers"],[[519,64]])
        self.assertIsNone(decode_footer(b[:at+47],at))
        bad=bytearray(b);struct.pack_into("<I",bad,at+20,0xfffffff0)
        self.assertIsNone(decode_footer(bad,at))
        bad=bytearray(b);struct.pack_into("<q",bad,at+48+32,0x7fffffffffffffff)
        self.assertIsNone(decode_header(bad,at+48,whole)[0])
        self.assertIsNone(decode_header(b,at+48,whole+4)[0])
    def test_duplicate_code_and_header(self):
        b,at,whole=fixture()
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);path=root/"material";path.write_bytes(b+b)
            programs={};occ=[]
            stats=scan_file(path,root,Hash(),programs,occ)
            self.assertEqual(stats["validated_header"],2)
            self.assertEqual(len(programs),1);self.assertEqual(len(occ),2)
            self.assertEqual(len(next(iter(programs.values()))["headers"]),1)
    def test_journal_checksums_and_bounds(self):
        code=struct.pack("<I",0xbf810000)
        payload=b"STGE"+struct.pack("<IQI",4,0,0)+struct.pack("<I",1)+code+struct.pack("<I",0)+struct.pack("<II",0,0)+struct.pack("<III",0,0,0)+bytes(16)
        frame=struct.pack("<I",len(payload)//4)+payload+struct.pack("<Q",fake_hash(payload))
        header=struct.pack("<I8sIQQ",8,b"KYPJRNL1",1,0,0)
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/"journal"
            p.write_bytes(header+frame)
            known,counts=journal_blocks(p,Hash());self.assertEqual(len(known),1);self.assertEqual(counts["STGE"],1)
            p.write_bytes(header+frame[:-1]);self.assertEqual(journal_blocks(p,Hash())[1]["torn"],1)
            p.write_bytes(header+frame[:-1]+bytes([frame[-1]^1]));self.assertEqual(journal_blocks(p,Hash())[1]["bad_checksum"],1)
if __name__=="__main__":unittest.main()
