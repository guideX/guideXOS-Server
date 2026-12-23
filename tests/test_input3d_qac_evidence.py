import copy
import unittest

from tools.input3d_qac_evidence import validate


def valid():
    child = dict(pid=20, start="2026-01-01T00:00:00Z", executable="qemu.exe", parent=10)
    return dict(grant=dict(id="abc", state="Granted", project="guideXOSServer",
                           mode="acceptance", owner_pid=10),
                reservation="abc", child=child, registered=copy.copy(child), qmp_pid=20,
                degraded=False, conflict=False, current_run=True, released=True,
                exit_verified=True, start="2026-01-01T00:00:00Z",
                end="2026-01-01T00:00:02Z",
                samples=[dict(utc=f"2026-01-01T00:00:0{i}Z", reservation="abc",
                              child=copy.copy(child), degraded=False) for i in (0, 1, 2)])


class EvidenceTests(unittest.TestCase):
    def test_valid(self):
        self.assertEqual(validate(valid()), [])

    def test_rejections(self):
        cases = {
            "missing grant": lambda r: r.pop("grant"),
            "conflict": lambda r: r.update(conflict=True),
            "generation mismatch": lambda r: r.update(reservation="other"),
            "stale census": lambda r: r["samples"][1].update(reservation="old"),
            "pid reuse": lambda r: r["registered"].update(start="later"),
            "missing identity": lambda r: r["child"].pop("start"),
            "delayed exit": lambda r: r.update(exit_verified=False),
            "wrong parent": lambda r: r["child"].update(parent=99),
            "wrong qmp": lambda r: r.update(qmp_pid=99),
            "cleanup": lambda r: r.update(released=False),
            "interval": lambda r: r["samples"].pop(),
            "duplicate": lambda r: r.update(duplicate=True),
            "historical": lambda r: r.update(historical=True),
            "degraded": lambda r: r.update(degraded=True),
        }
        for name, change in cases.items():
            with self.subTest(name=name):
                run = valid()
                change(run)
                self.assertTrue(validate(run))


if __name__ == "__main__":
    unittest.main()
