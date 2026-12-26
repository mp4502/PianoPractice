const test = require('node:test');
const assert = require('node:assert/strict');
require('../midi_monitor.js');

const { noteName, formatHex, parseMidiMessage, createLog } = globalThis.InkMidiMonitor;

test('parseMidiMessage formats hex and decodes channel and system MIDI messages', () => {
  assert.equal(noteName(60), 'C4');
  assert.equal(noteName(21), 'A0');
  assert.equal(formatHex([0x90, 60, 82]), '90 3C 52');

  const on = parseMidiMessage(new Uint8Array([0x90, 60, 82]), 123.4);
  assert.equal(on.kind, 'NOTE_ON');
  assert.equal(on.channel, 1);
  assert.equal(on.hex, '90 3C 52');
  assert.match(on.summary, /C4 \(#60\).*82/);

  const offZero = parseMidiMessage(new Uint8Array([0x92, 61, 0]), 200);
  assert.equal(offZero.kind, 'NOTE_OFF');
  assert.equal(offZero.channel, 3);
  assert.match(offZero.summary, /C#4 \(#61\)/);

  const cc = parseMidiMessage(new Uint8Array([0xb0, 64, 127]), 250);
  assert.equal(cc.kind, 'CC');
  assert.match(cc.summary, /延音踏板.*踩下/);

  const pb = parseMidiMessage(new Uint8Array([0xe0, 0x00, 0x40]), 300);
  assert.equal(pb.kind, 'PITCH_BEND');
  assert.equal(pb.value, 8192);
  assert.match(pb.summary, /\+0/);

  const rt = parseMidiMessage(new Uint8Array([0xfe]), 350);
  assert.equal(rt.kind, 'ACTIVE_SENSE');
  assert.equal(rt.isRealtime, true);
  assert.equal(rt.channel, null);
});

test('createLog tracks counts, deltaMs, realtime filter, pause, clear and TSV export', () => {
  const log = createLog(3);
  const e1 = log.push([0x90, 60, 80], 100.0, 'FP-30X');
  assert.equal(e1.seq, 1);
  assert.equal(e1.deltaMs, null);

  const e2 = log.push([0x80, 60, 64], 245.5, 'FP-30X');
  assert.equal(e2.seq, 2);
  assert.equal(e2.deltaMs, 145.5);

  // Realtime filtering
  log.state.ignoreRealtime = true;
  assert.equal(log.push([0xfe], 300.0, 'FP-30X'), null);
  assert.equal(log.push([0xf8], 310.0, 'FP-30X'), null);
  assert.equal(log.state.filtered, 2);
  assert.equal(log.state.total, 2);

  // Pause freezes updates
  log.state.paused = true;
  assert.equal(log.push([0x90, 64, 90], 400.0, 'FP-30X'), null);
  assert.equal(log.state.total, 2);
  log.state.paused = false;

  // Ring cap keeps newest 3
  log.push([0x90, 64, 90], 450.0, 'FP-30X');
  log.push([0x90, 67, 95], 500.0, 'FP-30X');
  assert.equal(log.state.total, 4);
  assert.equal(log.state.entries.length, 3);
  assert.equal(log.state.entries[0].seq, 4);
  assert.equal(log.state.entries[2].seq, 2);

  const tsv = log.toText();
  const lines = tsv.split('\n');
  assert.equal(lines.length, 4);
  assert.match(lines[1], /^2\t245\.5\t145\.5\tFP-30X\t3\t80 3C 40\tNOTE_OFF\t1\t/);

  log.clear();
  assert.equal(log.state.total, 0);
  assert.equal(log.state.filtered, 0);
  assert.equal(log.state.entries.length, 0);
});
