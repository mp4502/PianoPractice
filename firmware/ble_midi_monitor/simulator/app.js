// Browser-only transport. The WebAssembly module handles the 200x200 frame,
// every tap on that frame, reading the score, grading and measure drills.
(async () => {
  'use strict';
  const el = id => document.getElementById(id);
  const canvas = el('screen'), ctx = canvas.getContext('2d', {alpha:false});
  const bitmap = ctx.createImageData(200, 200);
  const encode = new TextEncoder(), decode = new TextDecoder('utf-8', {fatal:true});
  const bytes = text => Uint8Array.from(atob(text), c => c.charCodeAt(0));
  const songs = [], keys = new Map(), name = InkCompare.name;
  const engine = InkAudio(message);
  let device, current, base = 36;

  // Browser-side metronome synthesis mirroring firmware/main/metronome.c.
  const metroAudio = (() => {
    let ctx = null, timer = null, nextTime = 0, beat = 0;
    let cfg = {running: 0, bpm: 80, beats: 4, unit: 4, accent: 1};
    function click(t, accent) {
      const osc = ctx.createOscillator(), osc2 = ctx.createOscillator(), gain = ctx.createGain();
      const freq = accent ? 1320 : 880;
      osc.frequency.value = freq;
      osc2.frequency.value = freq * 2;
      const g2 = ctx.createGain();
      g2.gain.value = 0.25;
      gain.gain.setValueAtTime(0.0001, t);
      gain.gain.linearRampToValueAtTime(accent ? 0.32 : 0.2, t + 0.001);
      gain.gain.exponentialRampToValueAtTime(0.0001, t + 0.022);
      osc.connect(gain);
      osc2.connect(g2);
      g2.connect(gain);
      gain.connect(ctx.destination);
      osc.start(t); osc2.start(t);
      osc.stop(t + 0.025); osc2.stop(t + 0.025);
    }
    function tick() {
      if (!cfg.running || !ctx) return;
      const interval = 240 / (cfg.bpm * cfg.unit);
      while (nextTime < ctx.currentTime + 0.14) {
        click(nextTime, cfg.accent && beat === 0);
        beat = (beat + 1) % cfg.beats;
        nextTime += interval;
      }
    }
    function stop() {
      clearInterval(timer);
      timer = null;
      cfg.running = 0;
    }
    function sync(next) {
      if (!next?.running) { stop(); return; }
      const wasRunning = !!cfg.running;
      cfg = {...next};
      try {
        const Engine = window.AudioContext || window.webkitAudioContext;
        if (!ctx) ctx = new Engine();
        if (ctx.state === 'suspended') ctx.resume().catch(() => {});
        if (!wasRunning) {
          beat = 0;
          nextTime = ctx.currentTime + 0.02;
          timer = setInterval(tick, 40);
          tick();
        } else {
          beat %= cfg.beats;
        }
      } catch {
        stop();
        message('当前浏览器未启用音频，节拍器无法发声。');
      }
    }
    return {sync, stop};
  })();

  function playChime(focusDone) {
    try {
      const Engine = window.AudioContext || window.webkitAudioContext;
      const ctx = new Engine();
      const seq = focusDone ? [[1047, 0, .14], [1319, .14, .14], [1568, .28, .25]]
                            : [[784, 0, .14], [1047, .14, .22]];
      const start = ctx.currentTime + 0.02;
      for (const [f, off, dur] of seq) {
        const osc = ctx.createOscillator(), g = ctx.createGain();
        osc.frequency.value = f;
        g.gain.setValueAtTime(0.0001, start + off);
        g.gain.linearRampToValueAtTime(0.2, start + off + 0.01);
        g.gain.exponentialRampToValueAtTime(0.0001, start + off + dur);
        osc.connect(g); g.connect(ctx.destination);
        osc.start(start + off); osc.stop(start + off + dur + 0.03);
      }
      setTimeout(() => ctx.close().catch(() => {}), 800);
    } catch {}
  }

  function message(text = '') {
    el('notice').textContent = text;
    el('notice').hidden = !text;
  }

  const {instance} = await WebAssembly.instantiate(bytes(assets.wasm), {
    wasi_snapshot_preview1: {
      random_get(ptr, size) {
        crypto.getRandomValues(new Uint8Array(device.memory.buffer, ptr, size));
        return 0;
      }
    }
  });
  device = instance.exports;
  device._initialize();
  el('version').textContent = assets.version;

  const barName = bar => InkScore.barName({label:bar,pickup:bar===0});
  const whereText = step => barName(step.bar)+'，第 '+InkScore.beatText(step.beat)+' 拍'+
    (step.tuplet ? ' · '+InkScore.tupletLabel(step.tuplet) : '')+
    (step.value ? ' · '+InkScore.valueLabel(step.value) : '');

  function install(slot, data) {
    if (data.length > 512*1024) throw Error('转换后的曲谱超过 512 KiB，请先分段。');
    const doc = JSON.parse(decode.decode(data));
    new Uint8Array(device.memory.buffer, device.input(), data.length).set(data);
    if (!device.load(slot, data.length)) throw Error('固件无法读取这份曲谱，请用谱架重新导出。');
    const steps = [];
    let clock = 0;
    for (const m of doc.measures) {
      const unit = 4/m.time[1];
      for (const e of m.events) {
        const time = clock+(e.beat-1)*unit;
        steps.push({bar:m.pickup ? 0 : m.number, time, beat:e.beat, tuplet:e.tuplet, value:e.value, grace:!!e.grace,
          spell:e.spell, notes:InkCompare.sorted([...e.left, ...e.right])});
        if (e.grace) continue;
        let first = steps.length-1;
        while (first && steps[first-1].grace && steps[first-1].time===time) first--;
        const gap = Math.min(.125, (time-(steps[first-1]?.time??-Infinity))/(steps.length-first));
        for (let i=first; i<steps.length-1; i++) steps[i].time -= gap*(steps.length-1-i);
      }
      clock += m.time[0]*unit;
    }
    const windowMs = InkCompare.chordWindow(steps,doc.bpm);
    songs[slot] = {title:doc.title, bpm:doc.bpm, measures:doc.measures.length, pickup:doc.measures[0].pickup, steps, windowMs};
    const option = new Option(doc.title, String(slot));
    if (el('song').options[slot]) el('song').options[slot] = option;
    else el('song').append(option);
  }

  function pitchLabel(step,n) {
    const code=step.spell?.[step.notes.indexOf(n)];
    if (!code) return name(n);
    const alter={b:-1,n:0,'#':1}[code];
    return InkScore.written({...InkScore.pitchOf(n-alter),alter});
  }

  function readState() {
    const ptr = device.state(), mem = new Uint8Array(device.memory.buffer);
    return JSON.parse(decode.decode(mem.subarray(ptr, mem.indexOf(0, ptr))));
  }

  function paint() {
    const ptr = device.frame(), mem = new Uint8Array(device.memory.buffer, ptr, 5000);
    for (let i = 0; i < 40000; ++i) {
      const color = mem[i>>3] & (128 >> (i%8)) ? 255 : 0;
      const p = 4*i;
      bitmap.data[p] = bitmap.data[p+1] = bitmap.data[p+2] = color;
      bitmap.data[p+3] = 255;
    }
    ctx.putImageData(bitmap, 0, 0);
  }

  function choose(slot) {
    engine.stop();
    metroAudio.stop();
    device.choose(slot);
    message();
    update();
  }

  function tap(x, y = 175) {
    const result = device.tap(x, y);
    if (result === 2) el('file').click();
    else if (result) update();
  }

  function play(notes) {
    if (!notes.length) return;
    if (el('sound').checked) engine.play([[notes,0]]);
    const ms = Math.round(performance.now());
    for (const note of notes) {
      const key = keys.get(note);
      if (key) {
        key.classList.add('down');
        clearTimeout(key.off);
        key.off = setTimeout(() => key.classList.remove('down'), 180);
      }
      device.press(note,ms);
    }
    update();
  }

  function keyboardInput(note) {
    if (current.mode === 'lesson') tap(92);
    if (current.mode === 'guide' || current.mode === 'flow' || current.mode === 'midi_mon') play([note]);
  }

  function createKeys() {
    const black = n => [1,3,6,8,10].includes(n%12);
    const notes = Array.from({length:37}, (_,i) => i+base);
    const total = notes.filter(n => !black(n)).length;
    keys.clear();
    el('keys').replaceChildren();
    let white = 0;
    for (const midi of notes) {
      const b = document.createElement('button');
      b.setAttribute('aria-label', name(midi));
      b.dataset.key = midi;
      if (black(midi)) {
        b.className = 'black';
        b.style.left = (white/total*100) + '%';
        b.style.width = (62/total) + '%';
      } else {
        ++white;
        b.textContent = name(midi);
      }
      b.title = name(midi);
      // On touch, wait for a click so dragging to reveal more keys is silent.
      let fired = false;
      b.onpointerdown = event => {
        fired = event.pointerType !== 'touch' && event.button === 0;
        if (fired) keyboardInput(midi);
      };
      b.onclick = event => { if (!fired || !event.detail) keyboardInput(midi); };
      el('keys').append(b);
      keys.set(midi, b);
    }
    el('up').disabled = base === 72;
    el('down').disabled = base === 21;
  }

  function changeOctave(delta) {
    base = delta > 0 ? (base === 21 ? 24 : Math.min(72,base+12)) :
                       (base === 24 ? 21 : Math.max(21,base-12));
    createKeys();
    update(false);
  }

  function demo(mistakes) {
    const song = current.song, {steps,bpm} = songs[song];
    device.choose(song);
    device.tap(163, 175);
    for (const [i, step] of steps.entries()) {
      for (const n of step.notes) {
        if (mistakes && i===4 && n===45) continue;
        device.press(mistakes && i===2 && n===64 ? 66 : n, Math.round((step.time-steps[0].time)*60000/bpm));
      }
    }
    if (mistakes) device.press(61, Math.round((steps.at(-1).time-steps[0].time)*60000/bpm)+500);
    device.tap(151, 170);
    update();
  }

  function action(text, fn, style = '') {
    const btn = document.createElement('button');
    btn.textContent = text;
    btn.onclick = fn;
    btn.className = style;
    el(style === 'link' ? 'extra' : 'actions').append(btn);
  }

  function describe(tag, heading, text) {
    el('mode').textContent = tag;
    el('heading').textContent = heading;
    el('lead').textContent = text;
    canvas.setAttribute('aria-label', tag+'，'+heading);
  }

  function reference(song) {
    // Limit the amount of DOM for long scores. A reference is separate from
    // the device frame, which stays static during continuous practice.
    const ref = el('ref');
    if (ref.dataset.song !== String(current.song)) {
      ref.dataset.song = current.song;
      ref.replaceChildren();
      let bar, notes;
      for (const step of song.steps.slice(0,80)) {
        if (step.bar !== bar) {
          bar = step.bar;
          const row = document.createElement('div'), hint = document.createElement('span');
          hint.textContent = barName(bar);
          notes = document.createElement('b');
          row.append(hint,notes);
          ref.append(row);
        }
        notes.textContent += (notes.textContent ? '　' : '') + (step.grace?'倚音 ':'') + step.notes.map(n=>pitchLabel(step,n)).join('+');
      }
      if (song.steps.length > 80) ref.append('这里只列出前 80 组。');
    }
    ref.hidden = false;
  }

  function revealPitches(notes, comparison = []) {
    if (!notes.length) return;
    if (!notes.every(n => keys.has(n))) {
      const octaves = [21,24,36,48,60,72];
      // If a chord spans more than the keyboard, make at least one
      // pending key playable. Once it is accepted, reveal the next one.
      const fits = (low, n) => n >= low && n <= low+36;
      const fit = octaves.find(low => notes.every(n => fits(low,n))) ??
        (notes.some(n => keys.has(n)) ? base : octaves.find(low => fits(low,notes[0])));
      if (fit && fit !== base) {
        base = fit;
        createKeys();
      }
    }
    const scroller = el('keys').parentNode, box = scroller.getBoundingClientRect();
    if (scroller.scrollWidth <= scroller.clientWidth) return;
    const visible = notes.filter(n => keys.has(n)).map(n => keys.get(n).getBoundingClientRect());
    if (!visible.length) return;
    let left = visible[0].left, right = visible.at(-1).right;
    if (right-left > box.width) {
      if (visible.some(r => r.left >= box.left && r.right <= box.right)) return;
      right = visible[0].right;
    }
    // Keep the target in reach on narrow phones. If both fit, show the
    // mistaken key beside it without changing the selected octave.
    for (const n of comparison) {
      const key = keys.get(n);
      if (!key) continue;
      const rect = key.getBoundingClientRect();
      const l = Math.min(left, rect.left), r = Math.max(right, rect.right);
      if (r - l + 6 <= box.width) { left = l; right = r; }
    }
    if (left < box.left || right > box.right) {
      scroller.scrollLeft += (left+right-box.left-box.right)/2;
    }
  }

  function update(focus = true) {
    const next = readState();
    metroAudio.sync(next.metro);
    if (next.mode !== 'flow' || current?.mode !== 'flow' || current?.song !== next.song) paint();
    current = next;
    const s = current, song = songs[s.song], g = song.steps[s.at];
    el('song').value = String(s.song);
    el('info').textContent = InkScore.barCount(song.measures,song.pickup) + '　' + song.steps.length + ' 音组　' + song.bpm + ' BPM';
    el('menu').hidden = s.mode === 'lesson';
    el('ref').hidden = true;
    el('actions').replaceChildren();
    el('extra').replaceChildren();
    document.querySelector('.instrument').toggleAttribute('data-active',
        ['guide','browse','jump','metronome','pomo','heatmap','midi_mon','flow','paused','issue','report','finished'].includes(s.mode));
    const remaining = s.mode==='guide' ? g.notes.filter((_,i) => !(s.matched & (1<<i))) :
                      s.mode==='browse' ? g.notes : [];
    if (focus && (s.mode==='lesson' || s.mode==='guide' || s.mode==='browse')) {
      if (s.mode==='guide') revealPitches(remaining, s.mistakes);
      else if (s.mode==='browse') revealPitches(g.notes);
      else revealPitches(song.steps[0].notes);
    }
    for (const [n, b] of keys) {
      b.classList.toggle('target', remaining.includes(n));
      b.classList.toggle('mistake', s.mode === 'guide' && s.mistakes.includes(n));
      b.disabled = !s.connected || !['guide','flow','lesson','midi_mon'].includes(s.mode);
    }
    if (s.mode === 'lesson') {
      describe(s.connected ? '练习方式' : '离线模式（未连琴）', '今天怎么练？', s.error ||
        (s.connected ? '可连琴逐音或连弹，也可直接看谱或打开节拍器跟练。' :
                       '未连接蓝牙乐器时，可直接看谱翻页，或打开节拍器跟练。'));
      if (s.connected) {
        action('逐音练习', () => tap(96), 'main');
        action('连弹复盘', () => tap(163));
        action('看谱', () => tap(35, 126));
        action('节拍', () => tap(100, 126));
        action('番茄钟', () => tap(165, 126));
        action('MIDI 调试', () => tap(123, 18));
      } else {
        action('看谱', () => tap(35, 126), 'main');
        action('节拍', () => tap(100, 126));
        action('番茄钟', () => tap(165, 126));
        action('MIDI 调试', () => tap(123, 18));
        action('模拟连琴', () => tap(150, 175));
      }
      if (s.connected && s.song === 1) {
        action('演示错音对照 →', () => { tap(96); play([48,66]); }, 'link');
        action('演示三处差异 →', () => demo(true), 'link');
      }
      action(s.connected ? '切换为未连琴视图' : '恢复已连琴视图', () => {
        device.setConnected(s.connected ? 0 : 1);
        update();
      }, 'link');
    } else if (s.mode === 'browse') {
      const spell = n => pitchLabel(g, n);
      const marks = s.octaves.filter(Boolean);
      const metroHint = s.metro.running ? ' · 节拍器 ' + s.metro.bpm + ' BPM' : '';
      describe('看谱　' + (s.index + 1) + ' / ' + s.total + metroHint,
        g.notes.map(spell).join('  '),
        whereText(g) + '。点左右箭头翻组，点顶部小节号跳小节，点右上角开节拍器。');
      action('下一组', () => tap(176, 181), 'main');
      action('上一组', () => tap(23, 181));
      action('跳小节', () => { if (s.plain) tap(100, 100); tap(98, 15); });
      action(s.metro.running ? '节拍器 (' + s.metro.bpm + ')' : '节拍器', () => {
        if (s.plain) tap(100, 100);
        tap(172, 15);
      });
      action(s.plain ? '恢复提示' : '只看谱表', () => tap(100, s.plain ? 100 : 181), 'link');
      if (!s.plain && (marks.length || s.unfolded)) {
        action(s.unfolded ? '恢复八度线' : '展开八度线', () => tap(102, 97), 'link');
      }
    } else if (s.mode === 'jump') {
      describe('跳到小节　' + (s.jump.pos + 1) + ' / ' + s.jump.count,
        barName(s.jump.measure),
        '第 ' + (s.jump.group + 1) + ' 组起音。选好小节后点「跳转」。');
      action('跳转', () => tap(145, 175), 'main');
      action('−1 节', () => tap(75, 122));
      action('+1 节', () => tap(125, 122));
      action('取消', () => tap(45, 175), 'link');
    } else if (s.mode === 'metronome') {
      const meterLabel = s.metro.beats <= 1 ? '无重音' : s.metro.beats + '/' + s.metro.unit + ' 拍';
      describe('节拍器 · ' + meterLabel,
        s.metro.bpm + ' BPM',
        s.metro.running ? '打拍中。返回看谱页时节拍器会继续运行。' :
                          '点「开始」试听节拍器，可调节速度与拍号。');
      action(s.metro.running ? '停止' : '开始', () => tap(140, 175), 'main');
      action('−5 BPM', () => tap(25, 122));
      action('+5 BPM', () => tap(175, 122));
      action('切换拍号', () => tap(160, 16));
      action('返回', () => tap(40, 175), 'link');
    } else if (s.mode === 'pomo') {
      const mm = String(Math.floor(s.pomo.rem / 60)).padStart(2, '0');
      const ss = String(s.pomo.rem % 60).padStart(2, '0');
      const tag = s.pomo.phase === 0 ? '练琴番茄钟' : s.pomo.phase === 2 ? '休息计时' : '专注计时中';
      describe(tag, mm + ':' + ss, '今日已练 ' + s.log.todayMin + ' 分钟，连续 ' + s.log.streak + ' 天。专注期间返回看谱或练琴仍会在后台计时。');
      action(s.pomo.phase === 0 ? '开始专注' : s.pomo.running ? '暂停' : '继续', () => tap(140, 175), 'main');
      action('查看打卡热力图', () => tap(160, 16));
      if (s.pomo.phase === 0) {
        action('−5 分', () => tap(50, 122));
        action('+5 分', () => tap(150, 122));
      } else {
        action(s.pomo.phase === 2 ? '跳过休息' : '结束并结算', () => tap(100, 122));
      }
      action('返回', () => tap(40, 175), 'link');
    } else if (s.mode === 'heatmap') {
      describe('GitHub 风格打卡表', '今日 ' + s.log.todayMin + ' 分 · 连 ' + s.log.streak + ' 天',
        '1-bit 墨水屏用 5 级点阵灰度表示每日练琴时长（近 12 周）。手机连传谱热点时可看彩色绿色热力图。');
      action('返回番茄钟', () => tap(25, 16), 'main');
      action('填入示例打卡', () => { device.seedDemoLog(); update(); });
      action('+15 分钟', () => { device.addMinutes(15); update(); }, 'link');
    } else if (s.mode === 'midi_mon') {
      const m = s.mon || {packets:0, errors:0, paused:0, count:0};
      describe('MIDI 原始数据调试', m.paused ? '已暂停 · 共 ' + m.packets + ' 条' : '共收到 ' + m.packets + ' 条',
        m.relay ? '正在模拟电脑通过 PP-MIDI 接收琴键。暂停只影响调试画面，预览不会连接蓝牙。' :
          '点击下方琴键模拟发送 BLE MIDI 原始字节包，屏幕上实时显示 Hex 字节、包长与解析结果。');
      action(m.paused ? '继续显示' : '暂停显示', () => tap(100, 175), 'main');
      if (s.connected) action(m.relay ? '停止模拟转发' : '模拟 MIDI 转发', () => tap(165, 18));
      action('清空重来', () => tap(165, 175));
      action('返回', () => tap(33, 175), 'link');
    } else if (s.mode === 'catalog') {
      describe('本地曲库', '轻点曲名选曲', '墨水屏每页显示两首。点「传谱」从本机导入曲谱，导入内容仅在本页有效。');
      action('下一页', () => tap(170), 'main');
      action('返回', () => tap(33));
    } else if (s.mode === 'guide') {
      const label = (s.drill ? '小节重练' : '逐音练习') + '　' + (s.index+1) + ' / ' + s.total;
      const accepted = g.notes.filter((_,i) => s.matched & (1<<i));
      const played = InkCompare.sorted([...accepted, ...s.mistakes]);
      const spell = n=>pitchLabel(g,n);
      const marks = s.octaves.filter(Boolean);
      const octave = marks.length === 2 ? '上下两行分别按虚线标记移位。' :
        ({1:'8va 线内弹高一个八度。', '-1':'8vb 线内弹低一个八度。',
          2:'15ma 线内弹高两个八度。', '-2':'15mb 线内弹低两个八度。'})[marks[0]];
      const tip = octave ? octave+'音名已经对应实际琴键。' : '点下方琴键试弹，和弦可以分开按。';
      const hint = s.mistakes.length ?
        '左边是原谱，右边是实弹。'+(accepted.length ? '空心的 '+accepted.map(spell).join('、')+' 已弹对，' : '')+
          '错音是 '+s.mistakes.map(name).join('、')+'。' :
        whereText(g)+(g.grace ? '前的倚音，弹完再按主音。' :
          '。'+(s.matched ? '空心符头表示已经弹对。' : tip));
      describe(label, (s.matched ? '还差 ' : g.grace ? '倚音 ' : '应弹 ') + remaining.map(spell).join('  '), hint);
      if (s.mistakes.length) {
        canvas.setAttribute('aria-label', '左边应弹 '+g.notes.map(spell).join('、')+'，右边实弹 '+played.map(spell).join('、')+
          '，还差 '+remaining.map(spell).join('、'));
      }
      action('弹齐本组', () => play(remaining), 'main');
      action('试一个错音', () => {
        const target = remaining[remaining.length-1];
        let wrong = s.song===1 ? 66 : target;
        const direction = wrong > 96 ? -1 : 1;
        while (g.notes.includes(wrong)) wrong += direction;
        play([wrong]);
      });
      action(s.plain ? '恢复提示' : '只看谱表', () => tap(163,15), 'link');
      if (!s.plain && (marks.length || s.unfolded)) {
        action(s.unfolded ? '恢复八度线' : '展开八度线', () => tap(102,97), 'link');
      }
      action('暂停', () => { if (s.plain) tap(100,80); tap(18,15); }, 'link');
    } else if (s.mode === 'paused') {
      describe('已暂停', barName(g.bar), '本轮弹错 '+s.errors+' 次。继续后保留本组已经弹对的音。');
      action('继续', () => tap(164), 'main');
      action('重来', () => tap(94));
      if (s.drill) action('返回复盘', () => tap(32), 'link');
    } else if (s.mode === 'finished') {
      describe(s.drill ? '小节重练' : '逐音练习', '完成 '+s.total+' 组',
        s.errors ? '本轮错音 '+s.errors+' 次，所有目标音都已补齐。' : '所有目标音都已弹对。');
      action(s.drill ? '返回复盘' : '继续连弹', () => tap(s.drill ? 33 : 164), 'main');
      action('再练一次', () => tap(s.drill ? 155 : 89));
    } else if (s.mode === 'flow') {
      describe('连弹中 · 已记录 '+s.played+' 组', '按自己的速度弹',
        '按下琴键，'+song.windowMs+' 毫秒内的不同音会合成和弦。墨水屏保持静止，弹完再复盘。');
      reference(song);
      action('结束并复盘', () => tap(152), 'main');
      action('取消', () => tap(32));
      if (s.song===1) action('演示三处差异', () => demo(true), 'link');
      action('演示全对', () => demo(false), 'link');
    } else if (s.mode === 'report') {
      describe('连弹复盘', s.changes ? '发现 '+s.changes+' 处差异' : '音高全部正确',
        s.changes ? '点「查错」查看具体小节、拍点和音高。可针对任意一处重练整小节。' :
                    '原谱和实弹的音高与顺序一致。本次没有检查节奏。');
      if (s.changes) action('查看差异', () => tap(165), 'main');
      action('重新连弹', () => tap(s.changes ? 90 : 155), s.changes ? '' : 'main');
    } else if (s.mode === 'issue') {
      const where = song.steps[s.group];
      const issue = s.want === 255 ? '多弹了 '+name(s.got) : s.got === 255 ? '漏弹了 '+pitchLabel(where,s.want) :
                    '应弹 '+pitchLabel(where,s.want)+'，实弹 '+name(s.got);
      describe('第 '+(s.cursor+1)+' / '+s.changes+' 处', issue, whereText(where)+
        (where.grace ? '倚音' : '')+(s.position < 0 ? '前' : s.position > 0 ? '后' : '')+'。重练时只检查本小节，原复盘会保留。');
      action('练本节', () => tap(s.changes===1 ? 163 : 94), 'main');
      if (s.changes > 1) action('下一处', () => tap(169));
      action('返回总览', () => tap(22,17), 'link');
    }
  }

  el('file').onchange = async event => {
    const file = event.target.files[0];
    if (!file) return;
    event.target.value = '';
    try {
      if (file.size > 6e6) throw Error('文件过大，请先截取较短的片段。');
      const data = new Uint8Array(await file.arrayBuffer());
      const json = /\.json$/i.test(file.name) ? data :
          encode.encode(InkScore.exportCard(await InkScore.readFile(data,file.name.replace(/\.[^.]+$/, ''))));
      install(3, json);
      el('ref').removeAttribute('data-song');
      choose(3);
    } catch (e) {
      message(e instanceof SyntaxError || e instanceof TypeError ? '曲谱无法读取，请检查格式。' : e.message);
    }
  };
  el('import').onclick = () => el('file').click();
  el('song').onchange = () => choose(Number(el('song').value));
  el('reset').onclick = el('menu').onclick = () => choose(current.song);
  el('up').onclick = () => changeOctave(12);
  el('down').onclick = () => changeOctave(-12);
  el('sound').onchange = () => { if (!el('sound').checked) engine.stop(); };
  canvas.onclick = e => {
    const r = canvas.getBoundingClientRect();
    tap(Math.floor((e.clientX-r.left)*200/r.width), Math.floor((e.clientY-r.top)*200/r.height));
  };
  document.addEventListener('keydown', e => {
    if (e.repeat || e.metaKey || e.ctrlKey || e.altKey || e.target.nodeName === 'SELECT') return;
    if (current?.mode === 'browse' && (e.key === 'ArrowLeft' || e.key === 'ArrowRight')) {
      e.preventDefault();
      tap(e.key === 'ArrowRight' ? 176 : 23, current.plain ? 100 : 181);
      return;
    }
    const n = 'awsedftgyhujk'.indexOf(e.key.toLowerCase());
    if (n >= 0 && e.key.length===1) keyboardInput((base===21 ? 36 : base+24)+n);
  });
  window.addEventListener('resize', () => {
    if (current) update();
  });
  assets.songs.forEach((song,i) => install(i,bytes(song)));
  const today = new Date();
  device.setDay(today.getFullYear(), today.getMonth() + 1, today.getDate());
  setInterval(() => {
    if (!current?.pomo?.running) return;
    const ev = device.tick(Math.round(performance.now()));
    if (ev & 4) playChime(true);
    else if (ev & 8) playChime(false);
    if (ev || current.mode === 'pomo') update(false);
  }, 1000);
  createKeys();
  choose(songs.length === 4 ? 3 : 1);
})().catch(error => {
  document.getElementById('heading').textContent = '预览加载失败';
  document.getElementById('lead').textContent = '请用支持 WebAssembly 的浏览器打开完整的预览文件。';
  console.error(error);
});
