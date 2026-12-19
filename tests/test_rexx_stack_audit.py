import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'tools'))
import rexx_stack_audit as audit

class StackAuditTests(unittest.TestCase):
    def test_chain_and_branch(self):
        f = {n: (v, 'static') for n, v in [('a', 8), ('b', 16), ('c', 32)]}
        r = audit.audit('a', f, {'a': {'b', 'c'}}, {}, 64)
        self.assertEqual(r['conditional_bytes'], 8 + 32 + 128)

    def test_unknown_and_dynamic_fail_closed(self):
        for frames in [{'a': (8, 'static')},
                       {'a': (8, 'static'), 'b': (16, 'dynamic')}]:
            r = audit.audit('a', frames, {'a': {'b'}}, {})
            self.assertIsNone(r['conditional_bytes'])
            self.assertTrue(r['issues'])

    def test_uncapped_cycle(self):
        f = {n: (8, 'static') for n in 'abc'}
        r = audit.audit('a', f, {'a': {'b'}, 'b': {'a', 'c'}, 'c': {'b'}}, {'a': 3})
        self.assertIsNone(r['conditional_bytes'])

    def test_capped_cycle_includes_rejection(self):
        f = {'a': (8, 'static'), 'b': (16, 'static'), 'c': (32, 'static')}
        r = audit.audit('a', f, {'a': {'b'}, 'b': {'a', 'c'}}, {'a': 3})
        # Three active a frames, up to four uncapped segments, then c.
        self.assertEqual(r['conditional_bytes'], 3*8 + 4*16 + 32)

    def test_vcg_parser(self):
        with tempfile.TemporaryDirectory() as tmp:
            p = pathlib.Path(tmp) / 'test.ci'
            p.write_text('node: { title: "a" label: "a\\n8 bytes (static)" }\n'
                         'edge: { sourcename: "a" targetname: "__indirect_call" }\n')
            f, e, _ = audit.load_graph(p.parent)
            self.assertEqual(f['a'], (8, 'static'))
            self.assertIsNone(audit.audit('a', f, e, {})['conditional_bytes'])

if __name__ == '__main__':
    unittest.main()
