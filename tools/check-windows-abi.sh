#!/usr/bin/env bash
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
build=${1:?usage: check-windows-abi.sh <librime-build-dir>}

objects=$(find "$build/plugins/js-plugin" \
    \( -path '*rime-js-objs.dir*' -o -path '*rime-js-test-objs.dir*' \) \
    -name '*.o')
if [ -z "$objects" ]; then
    echo "no rime-js objects under $build/plugins/js-plugin" >&2
    exit 1
fi

# shellcheck disable=SC2086
python3 "$here/windows-abi-check.py" \
    --exports "$here/windows-exports.txt" $objects
