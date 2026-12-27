import unittest

from tooltest import ToolTest
from kwid import id32


class Id(ToolTest):
    def test_against_sha256(self):
        """The first bytes of the digests that FIPS 180-4 gives for "abc" and for the empty message."""
        self.assertEqual(id32(b'abc'), int.from_bytes(bytes.fromhex('ba7816bf'), 'little'))
        self.assertEqual(id32(b''), int.from_bytes(bytes.fromhex('e3b0c442'), 'little'))

    def test_export_keys(self):
        """The key of an export: id32(name, NUL, tag) with bit 0 set. Files in the field hold such keys."""
        for name, tag, key in (
                ('kw_tick_get', 'v=0;func;;', 0x584ae8f9),
                ('kw_tick_get', 'v=0;func;func()uint64;KW_CFG_TICK_HZ=1000,', 0x53abfde9),
                ('kw_tick_get', 'v=1;func;func()uint64;KW_CFG_TICK_HZ=1000,', 0xdc6eaa2d),
                ('fw_var', 'v=0;data;var int32;', 0x37312ff3),
                ('__aeabi_uldivmod', 'v=0;func;;', 0xcc3a1c07)):
            with self.subTest(name=name, tag=tag):
                self.assertEqual(id32(f'{name}\0{tag}'.encode()) | 1, key)

    def test_range_and_type(self):
        values = [id32(b'kwdev\0' + str(i).encode()) for i in range(1000)]
        self.assertTrue(all(0 <= v < 1 << 32 for v in values))
        self.assertEqual(len(set(values)), 1000)
        self.assertRaises(TypeError, id32, 'text')              # the caller chooses the encoding
                                                                # 호출자가 인코딩을 고른다.


if __name__ == '__main__':
    unittest.main()
