#!/bin/bash
set -eu
cd "$(dirname "$0")"
src=$(mktemp -d)
git clone https://github.com/arduino/BOSSA.git "$src"
git -C "$src" checkout --detach 65c14383561be23afb20309c17554928e17cb671
python3 - "$src/src/Samba.cpp" <<'PY'
from pathlib import Path
import sys
p = Path(sys.argv[1])
s = p.read_text()
marker = '        _port->flush();\n        writeBinary(buffer, size);'
if s.count(marker) != 1:
    sys.exit("Unexpected BOSSA USB write implementation")
p.write_text(s.replace(marker, marker.replace('        writeBinary', '        usleep(10000);\n        writeBinary')))
PY
make -C "$src" -j4 bossac MACOS_ARCH="$(uname -m)" \
  CXXFLAGS="-std=c++14 -Wno-error -nostdinc++ -isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
mkdir -p .mac-tools
install -m 755 "$src/bin/bossac" .mac-tools/bossac
