// Produce a reproducible stream of reference performances for test_flow.c.
// Each record contains a score, raw key presses and the expected note-level edits.
const {align, groupPlayed, sorted} = require('../../../compare.js');
let seed = 501357;
function random(n) {
    seed = (Math.imul(1664525, seed) + 1013904223) >>> 0;
    return Math.floor(seed / 2**32 * n);
}

const pitch = () => 21 + random(88);
for (let run = 0; run < 2500; ++run) {
    const score = Array.from({length: 1 + random(50)}, () => ({
        notes: sorted(Array.from({length: 1 + random(6)}, pitch))
    }));
    const keys = [];
    let ms = 128;
    for (const {notes} of score) {
        if (random(8) === 0) continue;
        if (random(6) === 0) keys.push({note: pitch(), ms: ms += 200});
        ms += 200;
        for (const note of notes) {
            if (random(6) === 0) continue;
            keys.push({note: random(6) === 0 ? pitch() : note, ms: ms += random(12)});
            if (random(8) === 0) keys.push({note: pitch(), ms: ms += random(80)});
        }
    }
    if (!keys.length) keys.push({note: 60, ms});
    const played = groupPlayed(keys);
    const {issues} = align(score, played);
    const count = type => issues.filter(i => i.type === type).length;
    console.log([
        score.length, keys.length,
        ...score.flatMap(a => [a.notes.length, ...a.notes]),
        ...keys.flatMap(k => [k.note, k.ms]),
        played.length, count('wrong'), count('miss'), count('extra'),
        ...issues.flatMap(i => [score.indexOf(i.row.anchor), i.row.a ? 0 : i.row.before ? -1 : 1,
                                i.want ?? 255, i.got ?? 255])
    ].join(' '));
}
