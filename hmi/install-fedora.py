#!/usr/bin/python3
"""Per-user Fedora/KDE installer. Run as the operator account."""
import argparse
from ipaddress import IPv4Address
import os
from pathlib import Path
import shutil
import shlex
from update import desktop_command, publish, git
import subprocess

ROOT = Path(__file__).resolve().parents[1]
MODES = ("simulator", "monitor", "machine")


def install(binary, args):
    home = Path.home()
    data = Path(os.getenv("XDG_DATA_HOME") or home / ".local/share")
    cfg = Path(os.getenv("XDG_CONFIG_HOME") or home / ".config")
    app = data / "lpm"
    desktop = home / "Desktop"
    if shutil.which("xdg-user-dir"):
        desktop = Path(subprocess.check_output(["xdg-user-dir", "DESKTOP"], text=True).strip())
    menu = data / "applications"
    run = home / ".local/bin/lpm"
    for folder in (app / "hmi", menu, desktop, cfg / "lpm", run.parent):
        folder.mkdir(parents=True, exist_ok=True)
    revision = git("rev-parse", "HEAD")
    if git("status", "--porcelain"):
        revision += "-modified"
    publish(binary, revision)
    draft = cfg / "lpm/machine-config.jsonc"
    if not draft.exists():
        shutil.copy2(ROOT / "controller/machine-config.jsonc", draft)
    run.write_text(f'''#!/usr/bin/python3
import argparse, os, fcntl, sys
from ipaddress import IPv4Address
from pathlib import Path
p = argparse.ArgumentParser()
p.add_argument("mode", choices={MODES!r})
p.add_argument("--address", type=IPv4Address, default="{args.address}")
p.add_argument("--fullscreen", action="store_true")
a = p.parse_args()
app = Path({str(app)!r})
lock = (app / "session.lock").open("a")
try:
    fcntl.flock(lock, fcntl.LOCK_SH | fcntl.LOCK_NB)
except BlockingIOError:
    sys.exit("LPM update in progress")
os.set_inheritable(lock.fileno(), True)
app = (app / "current").resolve(strict=True)
os.chdir(app)
os.environ.setdefault("LPM_MACHINE_CONFIG", {str(draft)!r})
binary = str(app / "lpm-hmi")
flags = ["--fullscreen"] if a.fullscreen else []
if a.mode == "simulator":
    os.execv("/usr/bin/python3", ["python3", "-m", "hmi.launcher", binary, *flags])
mode = "--clearcore-monitor" if a.mode == "monitor" else "--clearcore"
os.execv(binary, [binary, mode, str(a.address), *flags])
''')
    run.chmod(0o755)
    executable = str(run).replace("%", "%%")
    if any(c in executable for c in ('"', '\\', '$', '`', '\n')):
        raise SystemExit("Unsupported special character in launcher path")
    updater = run.with_name("lpm-update")
    updater.write_text("#!/bin/sh\nexec /usr/bin/python3 "+shlex.quote(str(ROOT / "hmi/update.py"))+"\n")
    updater.chmod(0o755)
    entry = menu / "lpm-update.desktop"
    entry.write_text(f"""[Desktop Entry]
Type=Application
Name=Update LPM
Icon=system-software-update
{desktop_command(executable)}
Terminal=false
Categories=Utility;
""")
    entry.chmod(0o755)
    if shutil.which("desktop-file-validate"):
        subprocess.run(["desktop-file-validate", entry], check=True)
    shutil.copy2(entry, desktop / entry.name)
    for mode, icon in zip(MODES, ("applications-development", "utilities-system-monitor", "applications-engineering")):
        name = "lpm-" + mode + ".desktop"
        entry = menu / name
        command = f'"{executable}" {mode}'
        entry.write_text(f"""[Desktop Entry]
Type=Application
Name=LPM {mode.title()}
Icon={icon}
Exec={command}{" --fullscreen" if args.fullscreen else ""}
Terminal=false
Categories=Utility;
Actions=Fullscreen;Windowed;

[Desktop Action Fullscreen]
Name=Open fullscreen
Exec={command} --fullscreen

[Desktop Action Windowed]
Name=Open windowed
Exec={command}
""")
        entry.chmod(0o755)
        if shutil.which("desktop-file-validate"):
            subprocess.run(["desktop-file-validate", entry], check=True)
        shutil.copy2(entry, desktop / name)
        if args.autostart == mode:
            (cfg / "autostart").mkdir(exist_ok=True)
            shutil.copy2(entry, cfg / "autostart/lpm.desktop")
    print(f"Installed {run} and four shortcuts in {desktop}. Controller file: {draft}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--address", type=IPv4Address, default="192.168.50.20")
    parser.add_argument("--fullscreen", action="store_true", help="Default desktop entries to fullscreen")
    parser.add_argument("--autostart", choices=MODES, help="Launch one mode at login")
    args = parser.parse_args()
    if os.geteuid() == 0 or not Path("/etc/fedora-release").exists():
        parser.error("Run on Fedora as the desktop user, without sudo")
    build = Path(os.getenv("XDG_CACHE_HOME") or Path.home() / ".cache") / "lpm/build"
    subprocess.run(["sudo", "dnf", "install", "git", "konsole", "gcc-c++", "make", "cmake", "python3",
                    "qt6-qtbase-devel", "qt6-qtdeclarative-devel", "qt6-qtserialport-devel",
                    "qt6-qtwayland", "desktop-file-utils", "xdg-user-dirs"], check=True)
    subprocess.run(["cmake", "-S", ROOT / "hmi", "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                    "-DBUILD_TESTING=ON"], check=True)
    subprocess.run(["cmake", "--build", build, "--parallel", "4"], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
    install(build / "lpm-hmi", args)
