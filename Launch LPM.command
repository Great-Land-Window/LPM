#!/bin/zsh
# Finder launches .command files in Terminal with an unspecified working directory.
set -eu
cd "${0:A:h}"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
build="$HOME/Library/Caches/LPM/hmi"
echo "Preparing the LPM touchscreen…"
cmake -S hmi -B "$build" -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="/opt/homebrew;/usr/local" \
    -DCMAKE_CXX_FLAGS="-isystem $(xcrun --show-sdk-path)/usr/include/c++/v1"
cmake --build "$build" --target lpm-hmi --parallel 4
if [[ "${1:-}" == "--clearcore-monitor" || "${1:-}" == "--clearcore" ]]; then
    exec "$build/lpm-hmi" "$@"
fi
exec /usr/bin/python3 -m hmi.launcher "$build/lpm-hmi" "$@"
