import pathlib
import re
import unittest


class Int80StackContract(unittest.TestCase):
    def test_service_return_releases_shadow_space(self):
        source = (pathlib.Path(__file__).resolve().parents[1] /
                  'kernel/arch/amd64/protected_task.asm').read_text()
        stub = source.split('gxos_amd64_user_exit_stub:', 1)[1].split(
            'gxos_amd64_user_exit_stub_end:', 1)[0]
        entry, resume = stub.split('call gxos_amd64_user_exit_dispatch', 1)
        self.assertIn('sub rsp, 32', entry)
        resume = resume.split('iretq', 1)[0]
        self.assertRegex(resume, r'add\s+rsp,\s*32[\s\S]*?pop\s+r15')
        pushes = re.findall(r'^\s*push\s+(\w+)', entry, re.MULTILINE)
        pops = re.findall(r'^\s*pop\s+(\w+)', resume, re.MULTILINE)
        self.assertEqual(pushes[::-1], pops)
        self.assertEqual(len(pushes), 15)


if __name__ == '__main__':
    unittest.main()
