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

    def test_shortcut_upgrade(self):
        home = self.app / "home"
        desktop = home / "Desktop/lpm-update.desktop"
        menu = self.app / "applications/lpm-update.desktop"
        executable = str(home / ".local/bin/lpm")
        launcher = home / ".local/bin/lpm-update"
        launcher.parent.mkdir(parents=True)
        launcher.write_text(update.updater_command() + "\n")
        launcher.chmod(0o755)
        for entry in (desktop, menu):
            entry.parent.mkdir(parents=True, exist_ok=True)
            entry.write_text(f'Exec=konsole --hold -e "{executable}-update"\n')
            entry.chmod(0o755)
        with patch.object(update, "APP", self.app / "lpm"), patch.object(Path, "home", return_value=home), \
                patch.object(update.shutil, "which", return_value=None):
            update.migrate_shortcuts()
            self.assertEqual(launcher.read_text(), update.updater_script())
            self.assertTrue(launcher.stat().st_mode & 0o100)
            for entry in (desktop, menu):
                self.assertNotIn("--hold", entry.read_text())
                self.assertIn("--desktop", entry.read_text())
                self.assertTrue(entry.stat().st_mode & 0o100)
            desktop.write_text("Exec=custom\n")
            update.migrate_shortcuts()
            self.assertEqual(desktop.read_text(), "Exec=custom\n")

    def test_updater_script_forwards_desktop_argument(self):
        launcher = self.app / "lpm-update"
        launcher.write_text(update.updater_script().replace("/usr/bin/python3", "/bin/echo", 1))
        result = subprocess.check_output(["/bin/sh", str(launcher), "--desktop"], text=True)
        self.assertEqual(result.strip(), f"{update.ROOT / 'hmi/update.py'} --desktop")

    def test_duplicate_desktop_update_skips_konsole(self):
        with (self.app / "desktop-update.lock").open("a") as lock, \
                patch.object(update.subprocess, "call", return_value=0) as launch:
            fcntl.flock(lock, fcntl.LOCK_EX)
            self.assertEqual(update.launch_desktop_update(), 0)
            launch.assert_not_called()
            fcntl.flock(lock, fcntl.LOCK_UN)
            self.assertEqual(update.launch_desktop_update(), 0)
            self.assertEqual(launch.call_args.args[0][:3], ["konsole", "--separate", "-e"])

    def test_desktop_only_waits_on_failure(self):
        with patch.dict(update.os.environ, LPM_UPDATE_DESKTOP="1"), patch.object(update, "update") as run, \
                patch.object(update.sys.stdin, "isatty", return_value=True), patch("builtins.input") as wait, \
                patch("builtins.print"):
            self.assertEqual(update.main(), 0)
            wait.assert_not_called()
            run.side_effect = SystemExit("busy")
            self.assertEqual(update.main(), 1)
            wait.assert_called_once()
            update.os.environ.pop("LPM_UPDATE_DESKTOP")
            self.assertEqual(update.main(), 1)
            wait.assert_called_once()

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

    def test_closing_session(self):
        path = self.app / "session.lock"
        with path.open("a") as session, path.open("a") as updater:
            fcntl.flock(session, fcntl.LOCK_SH)
            with patch.object(update.time, "sleep", side_effect=lambda _: session.close()) as wait:
                update.lock_for_update(updater)
                wait.assert_called_once()
            with path.open("a") as other, self.assertRaises(BlockingIOError):
                fcntl.flock(other, fcntl.LOCK_SH | fcntl.LOCK_NB)

    @patch("hmi.update.time.sleep")
    def test_other_updater(self, _sleep):
        with (self.app / "session.lock").open("a") as lock, patch.object(update, "git") as git:
            fcntl.flock(lock, fcntl.LOCK_EX)
            with self.assertRaisesRegex(SystemExit, "update is already running"):
                update.update()
            git.assert_not_called()

    @patch("hmi.update.time.sleep")
    def test_running_session(self, _sleep):
        with (self.app / "session.lock").open("a") as lock, patch.object(update, "git") as git:
            fcntl.flock(lock, fcntl.LOCK_SH)
            with self.assertRaisesRegex(SystemExit, "session is still running"):
                update.update()
            git.assert_not_called()

    def test_dirty_tree(self):
        with patch.object(update, "git", side_effect=[str(update.ROOT), " M hmi/main.cpp"]), \
                patch.object(subprocess, "run") as run:
            with self.assertRaisesRegex(SystemExit, "Local changes"):
                update.update()
            run.assert_not_called()
        self.assertEqual((self.app / "current").resolve(), self.old)
