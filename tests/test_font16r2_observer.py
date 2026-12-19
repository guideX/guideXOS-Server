import json
import unittest
from tools.fonts.font16r2_guest import accepted_markers


class ObserverTests(unittest.TestCase):
    def setUp(self):
        names = ("requested", "quiesced", "filesystem-start", "filesystem-complete",
                 "device-start", "device-complete", "accepted", "power-off")
        self.serial = "[VFS_WRITE_FILE] path=/fontsel0.cfg vfsStatus=VFS_OK\n" + "\n".join(
            "[SHUTDOWN-BARRIER] " + name for name in names)
        self.trace = "\n".join(json.dumps({"kind": "qmp-event", "response": event}) for event in (
            {"event": "SHUTDOWN", "data": {"guest": True, "reason": "guest-shutdown"}},
            {"event": "STOP"}))

    def test_complete(self):
        self.assertTrue(accepted_markers(self.serial, self.trace))

    def test_failure(self):
        self.assertFalse(accepted_markers(self.serial + "\n[SHUTDOWN-BARRIER] failed", self.trace))

    def test_order(self):
        self.assertFalse(accepted_markers(self.serial.replace("filesystem-complete", "missing"), self.trace))

    def test_host_shutdown(self):
        self.assertFalse(accepted_markers(self.serial, self.trace.replace("true", "false")))

    def test_missing_write(self):
        self.assertFalse(accepted_markers(self.serial.replace("VFS_OK", "VFS_ERR_IO"), self.trace))

    def test_missing_stop(self):
        self.assertFalse(accepted_markers(self.serial, self.trace.replace('"STOP"', '"OTHER"')))
