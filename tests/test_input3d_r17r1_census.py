import json
import tempfile
import unittest
from pathlib import Path

from tools.input3d_r17r1_census import analyze


class CensusTests(unittest.TestCase):
    def test_changes_and_missing_qmp_identity_are_preserved(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            row = ("[VTD-R17R1] bdf=0000:00:04.00 id=11E81234 "
                   "classrev=00FF0010 header=00 command={} bme={} rid=0020 "
                   "path=00:04.00 drhd=00000000FED90000 aliases=UNKNOWN "
                   "owner=UNKNOWN activity=UNKNOWN quiescence=UNKNOWN")
            lines = []
            for marker, command, bme in [("00", "0007", "1"), ("01", "0003", "0")]:
                lines.extend([f"[VTD-R17R1] BEGIN pass={marker}",
                              row.format(command, bme), f"[VTD-R17R1] END pass={marker}"])
            (run / "serial.log").write_text("\n".join(lines))
            (run / "qmp.log").write_text('UTC=test SEND query-pci\nUTC=test {"return": []}\n')
            result = analyze(run)
            self.assertFalse(result["atomic"])
            self.assertIn("0000:00:04.00", result["changed"])
            self.assertEqual(len(result["inventoryMismatches"]), 2)

    def test_duplicate_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            run = Path(directory)
            row = "[VTD-R17R1] bdf=0000:00:04.00 id=11E81234"
            (run / "serial.log").write_text("[VTD-R17R1] BEGIN pass=00\n" + row + "\n" + row)
            (run / "qmp.log").write_text("")
            with self.assertRaises(ValueError):
                analyze(run)
