"""Local release activation and failed-update checks, without network access."""
import fcntl
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from hmi import update


class Updates(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.app = Path(tmp.name)
        change = patch.object(update, "APP", self.app)
        change.start()
        self.addCleanup(change.stop)
        self.binary = self.app / "test-binary"
        self.binary.write_text("old")
        update.publish(self.binary, "first")
        self.old = (self.app / "current").resolve()

    def test_release_pair(self):
        self.binary.write_text("new")
        update.publish(self.binary, "second")
        self.assertEqual((self.app / "previous").resolve(), self.old)
        self.assertEqual((self.old / "lpm-hmi").read_text(), "old")
        self.assertEqual((self.app / "current/lpm-hmi").read_text(), "new")
        self.assertTrue((self.app / "current/simulator/fixture.json").is_file())

    def test_failed_build(self):
        with patch.object(subprocess, "run", side_effect=subprocess.CalledProcessError(1, "cmake")):
            with self.assertRaises(subprocess.CalledProcessError):
                update.rebuild("candidate")
        self.assertEqual((self.app / "current").resolve(), self.old)

    def test_running_session(self):
        with (self.app / "session.lock").open("a") as lock, patch.object(update, "git") as git:
            fcntl.flock(lock, fcntl.LOCK_SH)
            with self.assertRaisesRegex(SystemExit, "Close all"):
                update.update()
            git.assert_not_called()

    def test_dirty_tree(self):
        with patch.object(update, "git", side_effect=[str(update.ROOT), " M hmi/main.cpp"]), \
                patch.object(subprocess, "run") as run:
            with self.assertRaisesRegex(SystemExit, "Local changes"):
                update.update()
            run.assert_not_called()
        self.assertEqual((self.app / "current").resolve(), self.old)
