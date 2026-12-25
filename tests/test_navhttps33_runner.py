import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from navhttps33_run import evaluate_host_clock, guest_clock_samples_passed, qualification_passed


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
        self.lines += [self.clock_line()]
        self.lines += ['[NAVHTTPS32] result=PASS',
                       '[NAVHTTPS30] result=PASS production_time=disabled public_https=disabled',
                       '[NAVHTTPS29-GUEST-A] result=PASS', '[NAVHTTPS17-GUEST] tls_time_lease=PASS']

    @staticmethod
    def clock_line(wall_delta=5, rtc_delta=5, tick_seconds=4):
        return (f'[NAVHTTPS32-CLOCK] read=yes wall_before=000000006B2B0554 '
                f'wall_after={0x6B2B0554 + wall_delta:016X} ticks_before=0000000000000081 '
                f'ticks_after=0000000000000243 rtc_before=000147D4 '
                f'rtc_after={0x147D4 + rtc_delta:08X} rtc_delta={rtc_delta:08X} '
                f'wall_delta={wall_delta:016X} tick_seconds={tick_seconds:016X}')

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
        self.assertTrue(qualification_passed(content + boot + '\n' + self.clock_line() + boot +
            '\n[NAVHTTPS32] active-fixture-lease-before-reset=PASS', True))

    def test_raw_guest_clock_sample_rejects_adjustment_outside_tolerance(self):
        self.assertTrue(guest_clock_samples_passed(self.clock_line()))
        self.assertFalse(guest_clock_samples_passed(self.clock_line(wall_delta=2, rtc_delta=5)))
        # A one-second difference remains inside the guest's existing RTC
        # quantization bound and cannot establish host-clock immutability.
        self.assertTrue(guest_clock_samples_passed(self.clock_line(wall_delta=4, rtc_delta=5)))
        self.assertFalse(guest_clock_samples_passed('[NAVHTTPS32-CLOCK] read=no'))


class HostClockBoundaryTests(unittest.TestCase):
    def setUp(self):
        self.start_ns = 1_798_115_200_000_000_000
        self.base_mono = 10_000_000_000
        self.samples = [
            dict(wall_utc_ns=self.start_ns + i * 500_000_000,
                 monotonic_ns=self.base_mono + i * 500_000_000,
                 monotonic_read_uncertainty_ns=2_000)
            for i in range(3)
        ]
        self.start_utc = '2026-12-24T12:00:00+00:00'
        self.end_utc = '2026-12-24T12:00:02+00:00'

    def test_normal_wall_progression_matches_monotonic_elapsed_time(self):
        result = evaluate_host_clock(self.samples, [], 22222, self.start_utc, self.end_utc)
        self.assertTrue(result['valid'])
        self.assertTrue(result['boundary_passed'])
        self.assertEqual(result['max_wall_monotonic_deviation_ns'], 0)

    def test_host_wall_step_is_detected_and_attributed_separately(self):
        adjusted = [dict(sample) for sample in self.samples]
        adjusted[2]['wall_utc_ns'] += 1_068_000_000
        event = dict(time_utc='2026-12-24T12:00:01+00:00', provider='Microsoft-Windows-Kernel-General',
                     message="Process: '\\Device\\HarddiskVolume3\\Windows\\System32\\svchost.exe' (PID 20348).")
        result = evaluate_host_clock(adjusted, [event], 22222, self.start_utc, self.end_utc)
        self.assertTrue(result['wall_monotonic_step_detected'])
        self.assertTrue(result['host_adjustment_observed'])
        self.assertTrue(result['boundary_passed'])
        self.assertEqual(result['qemu_attributed_event_count'], 0)

    def test_qemu_attributed_adjustment_fails_boundary(self):
        event = dict(time_utc='2026-12-24T12:00:01+00:00',
                     message='Process: qemu-system-x86_64.exe (PID 22222).')
        result = evaluate_host_clock(self.samples, [event], 22222, self.start_utc, self.end_utc)
        self.assertFalse(result['boundary_passed'])
        self.assertEqual(result['reason'], 'windows-attributed-time-change-to-qemu')

    def test_unattributed_windows_event_fails_boundary(self):
        event = dict(time_utc='2026-12-24T12:00:01+00:00', message='System time changed')
        result = evaluate_host_clock(self.samples, [event], 22222, self.start_utc, self.end_utc)
        self.assertFalse(result['boundary_passed'])
        self.assertEqual(result['unattributed_in_window_event_count'], 1)

    def test_invalid_windows_event_timestamp_fails_closed(self):
        event = dict(time_utc='not-a-time', message='System time changed')
        result = evaluate_host_clock(self.samples, [event], 22222, self.start_utc, self.end_utc)
        self.assertFalse(result['valid'])
        self.assertEqual(result['reason'], 'invalid-windows-event-timestamp')

    def test_unattributed_step_and_invalid_measurements_fail_closed(self):
        adjusted = [dict(sample) for sample in self.samples]
        adjusted[2]['wall_utc_ns'] += 1_068_000_000
        result = evaluate_host_clock(adjusted, [], 22222, self.start_utc, self.end_utc)
        self.assertFalse(result['boundary_passed'])
        self.assertFalse(evaluate_host_clock(self.samples[:2], [], 22222,
                                             self.start_utc, self.end_utc)['valid'])


if __name__ == '__main__':
    unittest.main()
