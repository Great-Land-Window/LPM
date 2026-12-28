#!/bin/bash
# Build only unless explicitly invoked with --upload after isolation.
set -eu
cd "$(dirname "$0")"
case "${1:-}" in ''|--upload) ;; *) exit 2;; esac
fqbn=ClearCore:sam:clearcore
build=$(mktemp -d)
echo "Build directory $build"
grep -Fxq 'constexpr CommissionBank selectedBank = CommissionBank::INPUTS;' LPM_Commissioning/LPM_Commissioning.ino || {
  echo 'Expected INPUTS bank' >&2
  exit 1
}
arduino-cli compile --fqbn "$fqbn" --build-path "$build" LPM_Commissioning
port=$(arduino-cli board list --format json | python3 -c '
import json,sys
ports = [item["port"]["address"] for item in json.load(sys.stdin)["detected_ports"]
         if item["port"]["address"].startswith("/dev/cu.usbmodem")
         and any(b.get("fqbn")=="ClearCore:sam:clearcore" for b in item.get("matching_boards",[]))]
if len(ports)!=1: sys.exit("Expected exactly one ClearCore USB port")
print(ports[0])')
echo "ClearCore $port"
if [[ ${1:-} == --upload ]]; then
  uploader="$PWD/.mac-tools/bossac"
  [[ -x "$uploader" ]] || { echo "Run bash controller/build-mac-bossac.sh first" >&2; exit 1; }
  # Use an explicit recipe. A path override alone failed flash verification.
  recipe='"'"$uploader"'" -i -d --port={serial.port.file} -U -e -w -v --offset=0x4000 "{build.path}/{build.project_name}.bin" -R'
  arduino-cli upload --fqbn "$fqbn" --port "$port" --input-dir "$build" \
    --upload-property "tools.bossac.upload.pattern=$recipe" --verbose LPM_Commissioning
fi
