import unittest,plistlib
from unittest.mock import patch
from types import SimpleNamespace
import device

class Device(unittest.TestCase):
    def test_pnp(self):
        raw="USB\\VID_05ac&PID_1234\\serial\nUSB\\VID_0000&PID_1111"
        self.assertEqual(device.apple_usb_ids(raw.encode("utf-16le")),["VID_05AC&PID_1234"])
        self.assertEqual(device.apple_usb_ids(b""),[])
    def test_tunnel(self):
        uid="0"*40
        self.assertIn("127.0.0.1",device.usb("tunnel",uid))
        self.assertIn("-k",device.usb("crash",uid))
        self.assertRaises(ValueError,device.usb,"logs","")
    def test_private(self):
        self.assertRaises(ValueError,device.ssh,"8.8.8.8",22,"mobile")
        self.assertIn("StrictHostKeyChecking=yes",device.ssh("192.168.1.1",22,"mobile"))
    @patch("device.sp.run")
    @patch("device.sp.check_output")
    def test_mismatch(self,read,run):
        args=SimpleNamespace(host="127.0.0.1",port=2222,name="MemoryTest",action="install",apply=True)
        read.side_effect=[plistlib.dumps(dict(ProductVersion="4.2.1",BuildVersion="8C148")),b"iPhone2,1"]
        self.assertRaises(ValueError,device.remote,args)
        run.assert_not_called()
    @patch("device.sp.run")
    @patch("device.sp.check_output")
    def test_explicit(self,read,run):
        args=SimpleNamespace(host="127.0.0.1",port=2222,name="MemoryTest",action="remove",apply=False)
        read.side_effect=[plistlib.dumps(dict(ProductVersion="4.2.1",BuildVersion="8C148")),b"iPhone1,2"]*2
        self.assertRaises(ValueError,device.remote,args)
        run.assert_not_called()
        args.apply=True
        device.remote(args)
        self.assertEqual(run.call_args.args[0][-1],"dpkg -r local.legacy.memorytest")

if __name__=="__main__":unittest.main()
