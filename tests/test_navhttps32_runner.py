import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from navhttps32_run import qualification_passed


class QualificationResultTests(unittest.TestCase):
    def setUp(self):
        boot = '[NAVHTTPS32] case=boot-no-retained-lease result=PASS\n'
        self.complete = (boot + '[NAVHTTPS32] result=PASS\n' +
                         '[NAVHTTPS32] active-fixture-lease-before-reset=PASS\n' + boot)

    def test_completed_reset(self):
        self.assertTrue(qualification_passed(self.complete, True))

    def test_failed_assertion(self):
        failed = self.complete + '[NAVHTTPS32] case=crl-good result=FAIL\n'
        self.assertFalse(qualification_passed(failed, True))
        self.assertFalse(qualification_passed(failed, False))

    def test_missing_reset_or_summary(self):
        for missing in ('active-fixture-lease-before-reset=PASS', 'result=PASS'):
            self.assertFalse(qualification_passed(self.complete.replace(
                '[NAVHTTPS32] ' + missing, '[NAVHTTPS32] missing'), True))
        self.assertFalse(qualification_passed(self.complete.splitlines()[0], True))


if __name__ == '__main__':
    unittest.main()
