#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/ble_midi" "$tmp/device_picker" "$tmp/panel"; rmdir "$tmp"' EXIT
for module in ble_midi device_picker panel
do
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Imain "main/$module.c" \
        "tests/test_$module.c" -o "$tmp/$module"
    "$tmp/$module"
done
