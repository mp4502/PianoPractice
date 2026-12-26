const test = require('node:test');
const assert = require('node:assert/strict');
require('../pomodoro.js');

const { createStore, levelOf, calcStreak, dateKey, formatClock } = globalThis.InkPomodoro;

function memoryStorage() {
  const map = new Map();
  return {
    getItem(k) { return map.has(k) ? map.get(k) : null; },
    setItem(k, v) { map.set(k, String(v)); },
  };
}

test('pomodoro store accumulates minutes, pomodoros and GitHub levels', () => {
  const storage = memoryStorage();
  const store = createStore(storage);
  const d1 = new Date(2026, 11, 22);
  const d2 = new Date(2026, 11, 23);
  const d3 = new Date(2026, 11, 24);

  assert.equal(store.addSeconds(40, d1), false);
  assert.equal(store.addSeconds(30, d1), true); // 70s -> 1m
  assert.equal(store.today(d1).min, 1);
  assert.equal(store.addSeconds(29 * 60, d2), true);
  assert.equal(store.addSeconds(60 * 60, d3), true);
  store.addPomodoro(d3);

  // Persists and reloads cleanly.
  const reloaded = createStore(storage);
  assert.equal(reloaded.today(d1).min, 1);
  assert.equal(reloaded.today(d2).min, 29);
  assert.equal(reloaded.today(d3).min, 60);
  assert.equal(reloaded.today(d3).pomos, 1);
  assert.equal(calcStreak(reloaded.days, d3), 3);
  assert.equal(calcStreak(reloaded.days, new Date(2026, 11, 25)), 3); // today 0 still keeps streak from yesterday
  assert.equal(calcStreak(reloaded.days, new Date(2026, 11, 26)), 0);

  assert.equal(levelOf(0), 0);
  assert.equal(levelOf(1), 1);
  assert.equal(levelOf(15), 2);
  assert.equal(levelOf(30), 3);
  assert.equal(levelOf(60), 4);
  assert.equal(dateKey(d3), '2026-12-24');
  assert.equal(formatClock(25 * 60), '25:00');
  assert.equal(formatClock(65), '01:05');
});
