(function (root) {
  'use strict';
  const STORAGE_KEY = 'ink-piano-practice-log-v1';
  const IDLE_TIMEOUT_MS = 120000;

  function pad2(n) { return String(n).padStart(2, '0'); }
  function dateKey(d) {
    return d.getFullYear() + '-' + pad2(d.getMonth() + 1) + '-' + pad2(d.getDate());
  }
  function levelOf(mins) {
    if (!mins || mins <= 0) return 0;
    if (mins < 15) return 1;
    if (mins < 30) return 2;
    if (mins < 60) return 3;
    return 4;
  }
  function calcStreak(days, now = new Date()) {
    const cur = new Date(now.getFullYear(), now.getMonth(), now.getDate());
    const todayMin = days[dateKey(cur)]?.min || 0;
    if (todayMin === 0) cur.setDate(cur.getDate() - 1);
    let streak = 0;
    for (let i = 0; i < 366; i++) {
      const m = days[dateKey(cur)]?.min || 0;
      if (m <= 0) break;
      streak++;
      cur.setDate(cur.getDate() - 1);
    }
    return streak;
  }
  function formatClock(sec) {
    const s = Math.max(0, Math.floor(sec));
    return pad2(Math.floor(s / 60)) + ':' + pad2(s % 60);
  }
  function formatDuration(mins) {
    if (mins >= 600) return (mins / 60).toFixed(1) + ' 时';
    if (mins >= 60) {
      const h = Math.floor(mins / 60), m = mins % 60;
      return m ? h + ' 时 ' + m + ' 分' : h + ' 小时';
    }
    return mins + ' 分';
  }

  function createStore(storage) {
    let data = { days: {}, pendingSec: 0 };
    function load() {
      try {
        const raw = storage?.getItem(STORAGE_KEY);
        if (!raw) return;
        const parsed = JSON.parse(raw);
        if (parsed && typeof parsed.days === 'object' && parsed.days) {
          data = { days: parsed.days, pendingSec: Number(parsed.pendingSec) || 0 };
        }
      } catch {}
    }
    function save() {
      try { storage?.setItem(STORAGE_KEY, JSON.stringify(data)); } catch {}
    }
    function addSeconds(sec, now = new Date()) {
      if (!sec || sec <= 0) return false;
      const total = data.pendingSec + Math.floor(sec);
      const mins = Math.floor(total / 60);
      data.pendingSec = total % 60;
      if (!mins) return false;
      const k = dateKey(now);
      const entry = data.days[k] || { min: 0, pomos: 0 };
      entry.min = Math.min(1440, (entry.min || 0) + mins);
      data.days[k] = entry;
      save();
      return true;
    }
    function addPomodoro(now = new Date()) {
      const k = dateKey(now);
      const entry = data.days[k] || { min: 0, pomos: 0 };
      entry.pomos = (entry.pomos || 0) + 1;
      data.days[k] = entry;
      save();
    }
    function clear() {
      data = { days: {}, pendingSec: 0 };
      save();
    }
    load();
    return {
      get days() { return data.days; },
      addSeconds,
      addPomodoro,
      clear,
      today(now = new Date()) { return data.days[dateKey(now)] || { min: 0, pomos: 0 }; },
    };
  }

  function playChime(focusDone) {
    try {
      const Engine = root.AudioContext || root.webkitAudioContext;
      if (!Engine) return;
      const ctx = new Engine();
      const seq = focusDone ? [[1047, 0, .14], [1319, .14, .14], [1568, .28, .26]]
                            : [[784, 0, .14], [1047, .14, .22]];
      const start = ctx.currentTime + 0.02;
      for (const [freq, off, dur] of seq) {
        const osc = ctx.createOscillator(), gain = ctx.createGain();
        osc.frequency.value = freq;
        gain.gain.setValueAtTime(0.0001, start + off);
        gain.gain.linearRampToValueAtTime(0.18, start + off + 0.01);
        gain.gain.exponentialRampToValueAtTime(0.0001, start + off + dur);
        osc.connect(gain); gain.connect(ctx.destination);
        osc.start(start + off); osc.stop(start + off + dur + 0.03);
      }
      setTimeout(() => ctx.close().catch(() => {}), 800);
    } catch {}
  }

  function mount(container, badgeEl) {
    const store = createStore(root.localStorage);
    const el = Object.fromEntries(Array.from(container.querySelectorAll('[data-pomo]'), v => [v.dataset.pomo, v]));
    const state = {
      open: true,
      phase: 'idle', // 'idle' | 'focus' | 'break'
      focusMin: 25,
      breakMin: 5,
      remainingSec: 25 * 60,
      running: false,
      lastTickMs: 0,
      fracMs: 0,
      lastActivityMs: 0,
      autoAccumMs: 0,
    };

    function renderHeatmap() {
      const now = new Date();
      const today = new Date(now.getFullYear(), now.getMonth(), now.getDate());
      const todayWday = today.getDay();
      const weeks = 26;
      const grid = el.grid;
      const months = el.months;
      grid.replaceChildren();
      months.replaceChildren();

      let windowMin = 0, lastMonth = -1;
      for (let col = 0; col < weeks; col++) {
        const weekStart = new Date(today);
        weekStart.setDate(today.getDate() - ((weeks - 1 - col) * 7 + todayWday));
        const mLabel = document.createElement('span');
        if (weekStart.getMonth() !== lastMonth) {
          mLabel.textContent = (weekStart.getMonth() + 1) + '月';
          lastMonth = weekStart.getMonth();
        }
        months.append(mLabel);

        for (let row = 0; row < 7; row++) {
          const cell = document.createElement('button');
          cell.type = 'button';
          cell.className = 'hmCell';
          if (col === weeks - 1 && row > todayWday) {
            cell.classList.add('empty');
            grid.append(cell);
            continue;
          }
          const ago = (weeks - 1 - col) * 7 + todayWday - row;
          const dt = new Date(today);
          dt.setDate(today.getDate() - ago);
          const k = dateKey(dt);
          const rec = store.days[k] || { min: 0, pomos: 0 };
          windowMin += rec.min || 0;
          const lvl = levelOf(rec.min);
          cell.dataset.level = String(lvl);
          const text = k + ' · ' + (rec.min || 0) + ' 分钟' + (rec.pomos ? ' · ' + rec.pomos + ' 个番茄' : '');
          cell.title = text;
          cell.setAttribute('aria-label', text);
          if (ago === 0) cell.classList.add('today');
          cell.onclick = () => { el.tip.textContent = text; };
          grid.append(cell);
        }
      }

      const todayRec = store.today(now);
      const streak = calcStreak(store.days, now);
      el.todayMin.textContent = formatDuration(todayRec.min);
      el.streak.textContent = streak + ' 天';
      el.totalMin.textContent = formatDuration(windowMin);
      el.todayPomo.textContent = todayRec.pomos + ' 个';
    }

    function renderTimer() {
      const clock = formatClock(state.remainingSec);
      el.clock.textContent = clock;
      el.phase.textContent = state.phase === 'idle' ? '准备专注'
        : state.phase === 'break' ? (state.running ? '休息中' : '休息暂停')
        : (state.running ? '专注练琴中' : '已暂停');
      el.phase.classList.toggle('active', state.running);
      el.toggle.textContent = state.phase === 'idle' ? '开始专注'
        : state.running ? '暂停' : '继续';
      el.stop.hidden = state.phase === 'idle';
      el.stop.textContent = state.phase === 'break' ? '跳过休息' : '结束并保存';
      el.focusInput.disabled = state.phase !== 'idle';
      el.focusInput.value = String(state.focusMin);
      for (const btn of container.querySelectorAll('[data-preset]')) {
        btn.disabled = state.phase !== 'idle';
        btn.setAttribute('aria-pressed', String(Number(btn.dataset.preset) === state.focusMin));
      }
      if (badgeEl) {
        badgeEl.hidden = state.phase === 'idle';
        badgeEl.textContent = (state.phase === 'break' ? '休息 ' : '专注 ') + clock;
      }
      el.body.hidden = !state.open;
      el.collapse.setAttribute('aria-expanded', String(state.open));
    }

    function tick() {
      const now = performance.now();
      let logChanged = false;

      if (state.running && state.phase !== 'idle') {
        const delta = Math.min(5000, Math.max(0, now - state.lastTickMs));
        state.lastTickMs = now;
        state.fracMs += delta;
        const secs = Math.floor(state.fracMs / 1000);
        if (secs > 0) {
          state.fracMs %= 1000;
          const step = Math.min(secs, state.remainingSec);
          state.remainingSec -= step;
          if (state.phase === 'focus' && store.addSeconds(step)) {
            logChanged = true;
          }
          if (state.remainingSec === 0) {
            if (state.phase === 'focus') {
              store.addPomodoro();
              logChanged = true;
              playChime(true);
              state.phase = 'break';
              state.remainingSec = state.breakMin * 60;
              state.running = true;
              el.tip.textContent = '完成一个练琴番茄！休息 ' + state.breakMin + ' 分钟。';
            } else {
              playChime(false);
              state.phase = 'idle';
              state.remainingSec = state.focusMin * 60;
              state.running = false;
              el.tip.textContent = '休息结束，随时开始下一轮专注。';
            }
          }
          renderTimer();
        }
      } else if (state.lastActivityMs && (now - state.lastActivityMs) <= IDLE_TIMEOUT_MS) {
        // Auto-accumulate active practice minutes when Pomodoro focus is not running.
        state.autoAccumMs += 1000;
        if (state.autoAccumMs >= 60000) {
          state.autoAccumMs -= 60000;
          if (store.addSeconds(60)) logChanged = true;
        }
      } else {
        state.autoAccumMs = 0;
      }

      if (logChanged) renderHeatmap();
    }

    el.toggle.onclick = () => {
      if (state.phase === 'idle') {
        state.phase = 'focus';
        state.remainingSec = state.focusMin * 60;
        state.running = true;
        state.lastTickMs = performance.now();
        state.fracMs = 0;
      } else if (state.running) {
        state.running = false;
      } else {
        state.running = true;
        state.lastTickMs = performance.now();
        state.fracMs = 0;
      }
      renderTimer();
    };
    el.stop.onclick = () => {
      state.phase = 'idle';
      state.running = false;
      state.remainingSec = state.focusMin * 60;
      state.fracMs = 0;
      renderTimer();
      renderHeatmap();
    };
    el.focusInput.onchange = () => {
      const v = Math.round(Math.max(5, Math.min(60, Number(el.focusInput.value) || 25)));
      state.focusMin = v;
      if (state.phase === 'idle') state.remainingSec = v * 60;
      renderTimer();
    };
    for (const btn of container.querySelectorAll('[data-preset]')) {
      btn.onclick = () => {
        if (state.phase !== 'idle') return;
        state.focusMin = Number(btn.dataset.preset);
        state.remainingSec = state.focusMin * 60;
        renderTimer();
      };
    }
    el.collapse.onclick = () => {
      state.open = !state.open;
      renderTimer();
    };

    const interval = setInterval(tick, 1000);
    renderTimer();
    renderHeatmap();

    return {
      activity() { state.lastActivityMs = performance.now(); },
      destroy() { clearInterval(interval); },
    };
  }

  root.InkPomodoro = { mount, createStore, levelOf, calcStreak, dateKey, formatClock };
})(globalThis);
