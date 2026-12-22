import pathlib
import re
import unittest


class Int80StackContract(unittest.TestCase):
    def test_foreign_handle_wait_is_bounded(self):
        source = (pathlib.Path(__file__).resolve().parents[1] /
                  'kernel/arch/amd64/protected_task.asm').read_text()
        wait = source.split('s22r36_res_wait_for_owner:', 1)[1].split(
            's22r36_res_owner_ready:', 1)[0]
        self.assertIn('cmp qword [r14 + 32], 0', wait)
        self.assertIn('dec ecx', wait)
        self.assertIn('jnz s22r36_res_wait_for_owner', wait)
        self.assertIn('jmp s22r36_res_failure', wait)
        self.assertIn('mov ecx, 100000000', source.split(
            's22r36_res_wait_for_owner:', 1)[0][-120:])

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
