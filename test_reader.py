import unittest,subprocess
from pathlib import Path

class Reader(unittest.TestCase):
    def read(self,s):
        return subprocess.run([Path("out/reader.exe").resolve()],input=s.encode(),capture_output=True,check=True)
    def test_chunks(self):
        for i in range(37):
            r=self.read(" "*i+"""<HEAD>hide</HEAD><script>spy()</script><p>Київ<a href="/a>b">go</a><img alt="cat"><input name=x><div style="display:none">ad</div>End""")
            self.assertEqual(r.stdout.decode().strip(),"Київ [/a>b] go [image: cat]  [field: x] End")
    def test_bounds(self):
        r=self.read("<a "+"a"*3000+">"+"x"*200000)
        self.assertIn(b"truncated",r.stderr)
        self.assertLess(len(r.stdout),131075)
    def test_active(self):
        self.assertEqual(self.read('<a href="javascript:bad">ok</a>\x1b').stdout.strip(),b"ok")
