#!/usr/bin/env bash
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
web="${WICAN_WEBAPP:-$root/../WiCAN-ECU-Flasher/webapp}"
boards="$root/build/boards"
for board in E38 E39A E67 E78 E92 GPEC2A; do
    slot=$board
    if [[ $board == E39A ]]; then slot=E39; fi
    var=${slot}_KERNEL_PATH
    export "$var=${!var:-$boards/$board/$board-standalone-kernel.bin}"
    [[ -s ${!var} ]] || { echo "Missing ${!var}" >&2; exit 1; }
done

cd "$web"
npm run build
for asset in kernels/bundle.bin.gz app.js.gz; do
    gzip -t "distGZ/$asset"
    if [[ -n ${1:-} ]]; then
        curl --fail-with-body -X POST "${1%/}/upload/$asset" \
            -H 'Content-Type: application/octet-stream' --data-binary "@distGZ/$asset"
    fi
done
