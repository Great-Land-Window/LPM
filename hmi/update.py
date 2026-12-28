"""Update a Fedora installation from its original Git checkout."""
import fcntl
import os
from pathlib import Path
import shutil
import shlex
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
APP = Path(os.getenv("XDG_DATA_HOME") or Path.home() / ".local/share") / "lpm"


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def clean_revision():
    if Path(git("rev-parse", "--show-toplevel")).resolve() != ROOT:
        raise SystemExit("Expected the LPM repository root")
    if git("status", "--porcelain", "--untracked-files=all"):
        raise SystemExit("Local changes found. Preserve them and use a clean checkout.")
    return git("rev-parse", "HEAD")


def publish(binary, revision):
    # Keep Python modules and the Qt executable together across upgrades.
    releases = APP / "releases"
    releases.mkdir(parents=True, exist_ok=True)
    dest = Path(tempfile.mkdtemp(prefix=revision[:12]+"-", dir=releases))
    for package in ("simulator", "lpm_api"):
        folder = dest / package
        folder.mkdir()
        for file in (ROOT / package).glob("*.py"):
            shutil.copy2(file, folder)
    shutil.copy2(ROOT / "simulator/fixture.json", dest / "simulator")
    (dest / "hmi").mkdir()
    shutil.copy2(ROOT / "hmi/launcher.py", dest / "hmi")
    (dest / "hmi/__init__.py").touch()
    shutil.copy2(binary, dest / "lpm-hmi")
    (dest / "revision").write_text(revision+"\n")
    current = APP / "current"
    if current.is_symlink():
        previous = dest / "old"
        previous.symlink_to(current.resolve(strict=True))
        previous.replace(APP / "previous")
    link = dest / "new"
    link.symlink_to(dest)
    link.replace(current)


def updater_command():
    return "#!/bin/sh\nexec /usr/bin/python3 " + shlex.quote(str(ROOT / "hmi/update.py"))


def updater_script():
    return updater_command() + ' "$@"\n'


def desktop_command(executable):
    return f'Exec="{executable}-update" --desktop'


def migrate_shortcuts():
    # Existing updaters import rebuild() from the new checkout after pulling.
    home = Path.home()
    launcher = home / ".local/bin/lpm-update"
    if launcher.is_file() and not launcher.is_symlink():
        if launcher.read_text() == updater_command() + "\n":
            launcher.write_text(updater_script())
    executable = str(home / ".local/bin/lpm").replace("%", "%%")
    old_commands = {
        f'Exec=konsole --hold -e "{executable}-update"',
        f'Exec=konsole -e /usr/bin/env LPM_UPDATE_DESKTOP=1 "{executable}-update"',
    }
    desktop = home / "Desktop"
    if shutil.which("xdg-user-dir"):
        path = subprocess.check_output(["xdg-user-dir", "DESKTOP"], text=True).strip()
        if Path(path).is_absolute():
            desktop = Path(path)
    for folder in (APP.parent / "applications", desktop):
        entry = folder / "lpm-update.desktop"
        if not entry.is_file() or entry.is_symlink():
            continue
        lines = entry.read_text().splitlines()
        if old_commands.intersection(lines):
            lines = [desktop_command(executable) if line in old_commands else line for line in lines]
            entry.write_text("\n".join(lines) + "\n")


def rebuild(revision):
    with tempfile.TemporaryDirectory(prefix="lpm-build-") as build:
        for command in (
            ["cmake", "-S", "hmi", "-B", build, "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=ON"],
            ["cmake", "--build", build, "--parallel", "4"],
            ["ctest", "--test-dir", build, "--output-on-failure", "--no-tests=error", "--parallel", "3"],
            [sys.executable, "-m", "unittest", "hmi.test_update"],
            [sys.executable, "-m", "unittest", "discover", "-s", "simulator/tests", "-t", "."],
        ):
            subprocess.run(command, cwd=ROOT, check=True)
        if clean_revision() != revision:
            raise SystemExit("Checkout changed during the build")
        publish(Path(build) / "lpm-hmi", revision)
        try:
            migrate_shortcuts()
        except (OSError, subprocess.CalledProcessError, UnicodeError) as error:
            print(f"Installed, but could not refresh Update LPM shortcuts: {error}", file=sys.stderr)


def lock_for_update(lock):
    # Launchers hold shared locks. Only an updater holds an exclusive lock.
    # Allow the simulator to finish shutting down after its Qt window closes.
    for attempt in range(11):
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            return
        except BlockingIOError:
            if attempt < 10:
                time.sleep(0.1)
    try:
        fcntl.flock(lock, fcntl.LOCK_SH | fcntl.LOCK_NB)
    except BlockingIOError:
        raise SystemExit("An LPM update is already running.") from None
    # The last session may have exited between the two probes.
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except BlockingIOError:
        raise SystemExit("An LPM session is still running. Close it and retry Update LPM.") from None


def update():
    if not (APP / "current").is_symlink():
        raise SystemExit("Run hmi/install-fedora.py once to enable updates")
    with (APP / "session.lock").open("a") as lock:
        lock_for_update(lock)
        old = clean_revision()
        upstream = git("rev-parse", "--abbrev-ref", "@{upstream}")
        print(f"Checkout {old} tracking {upstream}", flush=True)
        subprocess.run(["git", "pull", "--ff-only", "--no-rebase", "--no-autostash"],
                       cwd=ROOT, check=True)
        new = clean_revision()
        if new != git("rev-parse", "@{upstream}"):
            raise SystemExit("Local commits differ from upstream. Installation unchanged.")
        print(f"Building {new}", flush=True)
        # Run the build recipe from the newly pulled revision under the same lock.
        subprocess.run([sys.executable, "-c", "from update import rebuild; import sys; rebuild(sys.argv[1])", new],
                       cwd=ROOT / "hmi", check=True)
        print(f"Installed {new}. Open LPM Simulator to verify.")


def launch_desktop_update():
    with (APP / "desktop-update.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return 0
        env = dict(os.environ, LPM_UPDATE_DESKTOP="1")
        return subprocess.call(["konsole", "--separate", "-e", sys.executable,
                                str(Path(__file__).resolve())], env=env)


def main():
    try:
        update()
    except (SystemExit, OSError, subprocess.CalledProcessError) as error:
        print(f"Update stopped. The installed build is unchanged.\n{error}", file=sys.stderr)
        if os.getenv("LPM_UPDATE_DESKTOP") == "1" and sys.stdin.isatty():
            try:
                input("Press Enter or close this window to dismiss.")
            except EOFError:
                pass
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(launch_desktop_update() if sys.argv[1:] == ["--desktop"] else main())
