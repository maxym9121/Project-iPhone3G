import unittest
from pathlib import Path
from legacy import Workspace
from loader32 import Harness,exercise
from inventory import inventory,match

NAME="/usr/lib/libRoutines.dylib"


class Loader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        w=Workspace(Path("loader/projects.json"))
        w.build("Routines")
        cls.root=w.out/"test-root"
        dst=cls.root/"usr/lib"
        dst.mkdir(parents=True,exist_ok=True)
        for key in ("Numbers","Routines"):
            p=w.dest(key)
            (dst/p.name).write_bytes(p.read_bytes())

    def setUp(self):
        self.h=Harness(self.root)
        self.h.load(NAME)

    def test_inventory(self):
        catalog=inventory(self.root)
        self.assertEqual(len(catalog["images"]),2)
        result=match(self.root/NAME[1:],catalog["images"])
        self.assertEqual(result["_add_one"],"export")
        self.assertEqual(result["dyld_stub_binder"],"unavailable")
    def test_copy(self):exercise(self.h,NAME,"memcpy")
    def test_fill(self):exercise(self.h,NAME,"memset")
    def test_length(self):exercise(self.h,NAME,"strlen")
    def test_math(self):exercise(self.h,NAME,"fabs")
    def test_syscall(self):
        self.assertEqual(self.h.call(NAME,"_test_pid")[0],314)
        self.assertIn("mock getpid",self.h.trace)
    def test_dependency(self):
        self.assertEqual(self.h.call(NAME,"_indirect")[0],42)
        self.assertIn("rebase",self.h.trace)
        self.assertIn(("lazy","_add_one"),self.h.trace)
    def test_nonlazy(self):
        self.assertEqual(self.h.call(NAME,"_read_external")[0],33)
        self.assertIn(("bind","_external_value"),self.h.trace)
    def test_missing(self):
        self.assertRaises(ValueError,self.h.call,NAME,"_absent")
        self.assertRaises(ValueError,self.h.load,"/../unknown.dylib")

if __name__=="__main__":unittest.main()
