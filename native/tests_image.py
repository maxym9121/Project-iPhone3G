from pathlib import Path
import tempfile
import unittest
from struct import pack
from image32 import Image, cache_index, compare, trie
from isa import scan, decode
from build import APP, OUT


class Analysis(unittest.TestCase):
    def test_isa(self):
        for path,count in ((OUT/"hello",27),(APP/"Mini",144)):
            obj=Image(path.read_bytes())
            self.assertEqual(len(scan(obj)),count)
            self.assertEqual(obj.target,0x40201)
            self.assertEqual(obj.entry,obj.syms["_start"][0])
    def test_reject_isa(self):
        for word in ("010000e3","500100f2"):
            with self.subTest(word=word):
                with self.assertRaises(ValueError): decode(bytes.fromhex(word),0)
    def test_thumb_entry(self):
        buf=bytearray((OUT/"hello").read_bytes())
        pos=buf.index(pack("<4I",5,84,1,17))
        buf[pos+80]|=32
        with self.assertRaises(ValueError): Image(buf)
    def test_method(self):
        obj=Image((APP/"Mini").read_bytes())
        encoding,imp=obj.classes()["MiniDelegate"]["applicationDidFinishLaunching:"]
        self.assertEqual(encoding,"v12@0:4@8")
        self.assertEqual(imp,obj.syms["-[MiniDelegate applicationDidFinishLaunching:]"][0])
        self.assertIn(imp,scan(obj))
    def test_fat(self):
        b=(OUT/"hello").read_bytes()
        fat=pack(">7I",0xcafebabe,1,12,6,28,len(b),2)+b
        self.assertIn("_puts",Image(fat).imports)
        with self.assertRaises(ValueError):Image(fat[:-1])
    def test_cache(self):
        b=pack("<16s4I",b"dyld_v1   armv6",32,1,64,1)
        b+=pack("<QQQII",0x1000,128,0,5,5)+pack("<QQQII",0x1068,0,0,96,0)+b"/a\0"
        self.assertEqual(cache_index(b),{"/a":104})
    def test_exports(self):
        self.assertEqual(trie(b"\0\1_x\0\6\2\0\1\0"),{"_x"})
        with self.assertRaises(ValueError):trie(b"\0\1x\0\0")
    def test_absence(self):
        with tempfile.TemporaryDirectory(dir=OUT) as d:
            root=Path(d)
            hello=Image((OUT/"hello").read_bytes())
            self.assertEqual(compare(hello,root)["_puts"],"unavailable")
            file=root/"usr/lib/libSystem.B.dylib"
            file.parent.mkdir(parents=True)
            file.write_bytes((OUT/"stub1.dylib").read_bytes())
            self.assertEqual(compare(hello,root)["_puts"],"not found")
            file.write_bytes((OUT/"stub0.dylib").read_bytes())
            self.assertEqual(compare(hello,root)["_puts"],"export")

if __name__=="__main__":unittest.main()

