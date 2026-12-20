import struct, unittest
from check import check
def fixture(dep=b"/usr/lib/libSystem.B.dylib",sub=6,minimum=0x40200):
    parts=[struct.pack("<II",i,8) for i in [1,5,14]]
    parts.append(struct.pack("<4I",37,16,minimum,0))
    parts.append(struct.pack("<6I40s",12,64,24,0,0,0,dep))
    body=b"".join(parts)
    return struct.pack("<7I",0xfeedface,12,sub,2,len(parts),len(body),0)+body

class Header(unittest.TestCase):
    def test_commands(self):
        self.assertEqual(check(fixture()),["/usr/lib/libSystem.B.dylib"])
        for bad in [fixture(sub=9),fixture(minimum=0x50000),fixture(b"evil"),fixture()[:-1]]:
            self.assertRaises(ValueError,check,bad)
        self.assertRaises(ValueError,check,fixture(),True)
