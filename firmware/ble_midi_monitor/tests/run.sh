#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -f "$tmp/test"; rmdir "$tmp"' EXIT
build_test() {
    name=$1
    shift
    "${CC:-cc}" -std=c11 -UNDEBUG -Wall -Wextra -Werror -Imain "$@" \
        "tests/test_$name.c" -o "$tmp/test"
    "$tmp/test"
    if [ "$name" = flow ] && command -v node >/dev/null 2>&1 &&
        node -e 'process.exit(parseInt(process.versions.node) < 18 ? 1 : 0)'
    then
        node tests/flow_cases.cjs | "$tmp/test" --reference
    fi
}
for module in ble_midi device_picker live_notes live_refresh card_score catalog metronome
do
    build_test "$module" "main/$module.c"
done
build_test midi_monitor main/midi_monitor.c main/ble_midi.c
build_test relay_packet main/relay_packet.c main/ble_midi.c
build_test relay main/relay.c main/relay_packet.c main/ble_midi.c main/keys.c main/live_notes.c
build_test browse main/browse.c main/lesson.c main/card_score.c main/catalog.c
build_test pomodoro main/pomodoro.c main/practice_log.c
build_test panel main/panel.c main/staff.c main/practice_log.c main/midi_monitor.c main/ble_midi.c
build_test live_flow main/ble_midi.c main/live_notes.c main/live_refresh.c main/staff.c main/panel.c main/practice_log.c main/midi_monitor.c
build_test sd_flow main/card_score.c main/catalog.c main/panel.c main/staff.c main/practice_log.c main/midi_monitor.c main/ble_midi.c
build_test guide main/guide.c main/lesson.c main/card_score.c main/catalog.c
build_test guided_flow main/ble_midi.c main/live_notes.c main/keys.c main/guide.c main/lesson.c \
    main/card_score.c main/catalog.c main/panel.c main/staff.c main/practice_log.c main/midi_monitor.c
build_test score_store main/score_store.c main/card_score.c main/catalog.c main/lesson.c
build_test flow main/flow.c main/guide.c main/lesson.c main/card_score.c main/catalog.c \
    main/ble_midi.c main/live_notes.c main/keys.c
