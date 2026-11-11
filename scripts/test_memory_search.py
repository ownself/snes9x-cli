"""Synthetic tests: no ROM or copyrighted game data required."""
import unittest
from memory_search import compare


class SearchTests(unittest.TestCase):
    def test_width_endian_narrowing(self):
        for width in (1, 2, 3, 4):
            for endian in ('little', 'big'):
                with self.subTest(width=width, endian=endian):
                    a=(10).to_bytes(width,endian)+(100).to_bytes(width,endian)
                    b=(12).to_bytes(width,endian)+(99).to_bytes(width,endian)
                    found=compare(a,b,width=width,endian=endian,stride=width,relation='increased')
                    self.assertEqual([r['offset'] for r in found],[0])
                    narrowed=compare(b,b,width=width,endian=endian,relation='equal',value=12,candidates=[r['offset'] for r in found])
                    self.assertEqual(len(narrowed),1)

    def test_signed_and_delta(self):
        found=compare(bytes([255]),bytes([254]),signed=True,relation='delta',delta=-1)
        self.assertEqual(found[0]['after'],-2)
        self.assertEqual(compare(bytes([255]),bytes([0]),relation='delta',delta=1),[])

    def test_validation(self):
        for kwargs in ({'width':5},{'stride':0},{'relation':'equal'},{'relation':'delta'}, {'candidates':[-1]}):
            with self.subTest(kwargs=kwargs),self.assertRaises(ValueError):
                compare(b'12',b'34',**kwargs)
        with self.assertRaises(ValueError):compare(b'1',b'12')


if __name__=='__main__':unittest.main()
