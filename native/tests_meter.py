"""Check callback parity including rejected accesses with a real audited image."""
import os
from pathlib import Path
from unittest import TestCase, main
from unittest.mock import patch
from guest_metrics import Meter
from legacy import Workspace


class Hooks(TestCase):
    def test_bounds_and_parity(self):
        path = Workspace(Path("diagnostics/projects.json")).dest("CryptoTest")
        results = []
        for mode in sorted({"0", os.getenv("FAST_METER", "0")}):
            with patch.dict(os.environ, FAST_METER=mode):
                m = Meter(path)
            a = 0x810000
            m.cpu.mem_map(a, 4096)
            m.cpu.mem_write(a, bytes(range(96)))
            bounds = [(a, a+65, False), (a+128, a+160, True)]
            fn = "_crypto_ossl_sha256_hash"
            m.call(fn, (a, 65, a+128), bounds)
            results.append((m.metrics(), m.cpu.mem_read(a+128, 32)))
            with self.assertRaises(ValueError):
                m.call(fn, (a, 65, a+128), bounds[:1])
        self.assertEqual(results[0], results[-1])


if __name__ == "__main__":
    main()
