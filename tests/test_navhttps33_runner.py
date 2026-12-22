import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from navhttps33_run import qualification_passed


class QualificationTests(unittest.TestCase):
    def setUp(self):
        cases = ('insufficient-agreement', 'production-public-https-disabled',
                 'production-crl-time-gate-closed', 'production-revocation-verdict-fail-closed',
                 'rtc-wall-monotonic-consistency', 'restricted-root-callback-no-sct',
                 'crl-good', 'crl-revoked', 'crl-signature', 'crl-scope', 'crl-reasons',
                 'crl-stale', 'crl-future', 'crl-issuer', 'crl-missing',
                 'crl-missing-intermediate', 'crl-duplicate-issuer',
                 'certificate-reason-partition', 'certificate-crl-issuer')
        self.lines = [f'[NAVHTTPS32] case={case} result=PASS' for case in cases]
        self.lines += ['[NAVHTTPS32] result=PASS',
                       '[NAVHTTPS30] result=PASS production_time=disabled public_https=disabled',
                       '[NAVHTTPS29-GUEST-A] result=PASS', '[NAVHTTPS17-GUEST] tls_time_lease=PASS']

    def test_required_observations(self):
        self.assertTrue(qualification_passed('\n'.join(self.lines), False))
        self.assertFalse(qualification_passed('', False))
        for index in range(len(self.lines)):
            with self.subTest(index=index):
                self.assertFalse(qualification_passed('\n'.join(self.lines[:index] + self.lines[index+1:]), False))

    def test_failure_and_reset(self):
        content = '\n'.join(self.lines)
        self.assertFalse(qualification_passed(content + '\n[NAVHTTPS32] case=crl-good result=FAIL', False))
        self.assertFalse(qualification_passed(content, True))
        boot = '\n[NAVHTTPS32] case=boot-no-retained-lease result=PASS'
        self.assertFalse(qualification_passed(content + boot, True))
        self.assertTrue(qualification_passed(content + boot + boot +
            '\n[NAVHTTPS32] active-fixture-lease-before-reset=PASS', True))


if __name__ == '__main__':
    unittest.main()
