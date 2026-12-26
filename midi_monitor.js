(function (root) {
  'use strict';

  const NOTE_NAMES = ['C', 'C#', 'D', 'D#', 'E', 'F', 'F#', 'G', 'G#', 'A', 'A#', 'B'];
  const CC_NAMES = {
    1: '调制轮',
    7: '音量',
    10: '声像',
    11: '表情',
    64: '延音踏板',
    66: '持音踏板',
    67: '弱音踏板',
    120: '全部静音',
    123: '全部松键',
  };

  function noteName(n) {
    return NOTE_NAMES[n % 12] + (Math.floor(n / 12) - 1);
  }

  function formatHex(bytes) {
    const out = [];
    for (let i = 0; i < bytes.length; i++) {
      out.push((bytes[i] & 0xff).toString(16).toUpperCase().padStart(2, '0'));
    }
    return out.join(' ');
  }

  function parseMidiMessage(rawBytes, timeStamp = 0) {
    const bytes = rawBytes instanceof Uint8Array ? rawBytes : Uint8Array.from(rawBytes || []);
    const len = bytes.length;
    const hex = formatHex(bytes);
    if (!len) {
      return {
        status: 0, hex: '', len: 0, kind: 'EMPTY', channel: null,
        summary: '空消息', isRealtime: false, timeStamp,
      };
    }

    const status = bytes[0];
    const d1 = len > 1 ? bytes[1] : 0;
    const d2 = len > 2 ? bytes[2] : 0;

    if (status >= 0xf0) {
      if (status === 0xf0) {
        return {
          status, hex, len, kind: 'SYSEX', channel: null,
          summary: '系统独占 (' + len + ' B)', isRealtime: false, timeStamp,
        };
      }
      if (status === 0xf8) {
        return {
          status, hex, len, kind: 'CLOCK', channel: null,
          summary: 'MIDI 时钟 (0xF8)', isRealtime: true, timeStamp,
        };
      }
      if (status === 0xfe) {
        return {
          status, hex, len, kind: 'ACTIVE_SENSE', channel: null,
          summary: '活跃检测 (0xFE)', isRealtime: true, timeStamp,
        };
      }
      const rtNames = {
        0xfa: ['START', '开始 (0xFA)'],
        0xfb: ['CONTINUE', '继续 (0xFB)'],
        0xfc: ['STOP', '停止 (0xFC)'],
        0xff: ['RESET', '复位 (0xFF)'],
      };
      if (rtNames[status]) {
        return {
          status, hex, len, kind: rtNames[status][0], channel: null,
          summary: rtNames[status][1], isRealtime: true, timeStamp,
        };
      }
      return {
        status, hex, len, kind: 'SYSTEM', channel: null,
        summary: '系统消息 0x' + status.toString(16).toUpperCase().padStart(2, '0'),
        isRealtime: false, timeStamp,
      };
    }

    const type = status & 0xf0;
    const channel = (status & 0x0f) + 1;

    if (type === 0x90 && d2 > 0) {
      return {
        status, hex, len, kind: 'NOTE_ON', channel, note: d1, velocity: d2,
        summary: noteName(d1) + ' (#' + d1 + ') · 力度 ' + d2,
        isRealtime: false, timeStamp,
      };
    }
    if (type === 0x80 || (type === 0x90 && d2 === 0)) {
      return {
        status, hex, len, kind: 'NOTE_OFF', channel, note: d1, velocity: d2,
        summary: noteName(d1) + ' (#' + d1 + ') · 力度 ' + d2,
        isRealtime: false, timeStamp,
      };
    }
    if (type === 0xb0) {
      const ccLabel = CC_NAMES[d1] ? ' (' + CC_NAMES[d1] + ')' : '';
      const pedalState = (d1 === 64 || d1 === 66 || d1 === 67) ? (d2 >= 64 ? ' [踩下]' : ' [松开]') : '';
      return {
        status, hex, len, kind: 'CC', channel, cc: d1, value: d2,
        summary: 'CC ' + d1 + ccLabel + ' = ' + d2 + pedalState,
        isRealtime: false, timeStamp,
      };
    }
    if (type === 0xa0) {
      return {
        status, hex, len, kind: 'POLY_AT', channel, note: d1, value: d2,
        summary: '复音触后 ' + noteName(d1) + ' = ' + d2,
        isRealtime: false, timeStamp,
      };
    }
    if (type === 0xc0) {
      return {
        status, hex, len, kind: 'PROGRAM', channel, value: d1,
        summary: '音色 Program #' + d1,
        isRealtime: false, timeStamp,
      };
    }
    if (type === 0xd0) {
      return {
        status, hex, len, kind: 'CH_AT', channel, value: d1,
        summary: '通道触后 = ' + d1,
        isRealtime: false, timeStamp,
      };
    }
    if (type === 0xe0) {
      const value = (d2 << 7) | d1;
      const offset = value - 8192;
      return {
        status, hex, len, kind: 'PITCH_BEND', channel, value,
        summary: '弯音 ' + value + ' (' + (offset >= 0 ? '+' : '') + offset + ')',
        isRealtime: false, timeStamp,
      };
    }

    return {
      status, hex, len, kind: 'RAW', channel: null,
      summary: '非标准状态字节 0x' + status.toString(16).toUpperCase().padStart(2, '0'),
      isRealtime: false, timeStamp,
    };
  }

  function createLog(maxEntries = 300) {
    const state = {
      entries: [],
      total: 0,
      filtered: 0,
      lastTs: null,
      paused: false,
      ignoreRealtime: false,
    };

    function push(bytes, timeStamp = 0, source = 'MIDI') {
      if (state.paused) return null;
      const parsed = parseMidiMessage(bytes, timeStamp);
      if (state.ignoreRealtime && (parsed.status === 0xf8 || parsed.status === 0xfe)) {
        state.filtered++;
        return null;
      }
      state.total++;
      const deltaMs = state.lastTs === null ? null : Math.max(0, timeStamp - state.lastTs);
      state.lastTs = timeStamp;
      const entry = {
        seq: state.total,
        source,
        deltaMs,
        ...parsed,
      };
      state.entries.unshift(entry);
      if (state.entries.length > maxEntries) {
        state.entries.length = maxEntries;
      }
      return entry;
    }

    function clear() {
      state.entries.length = 0;
      state.total = 0;
      state.filtered = 0;
      state.lastTs = null;
    }

    function toText() {
      const header = '#\ttime_ms\tdelta_ms\tsource\tlen\thex\ttype\tch\tsummary';
      const rows = state.entries.slice().reverse().map(e => [
        e.seq,
        Number(e.timeStamp || 0).toFixed(1),
        e.deltaMs === null ? '-' : e.deltaMs.toFixed(1),
        e.source,
        e.len,
        e.hex,
        e.kind,
        e.channel === null ? '-' : e.channel,
        e.summary,
      ].join('\t'));
      return [header, ...rows].join('\n');
    }

    return { state, push, clear, toText };
  }

  function mount(section, toggleBtn, connectBtn) {
    const q = name => section.querySelector('[data-mon="' + name + '"]');
    const el = {
      status: q('status'),
      count: q('count'),
      filtered: q('filtered'),
      pause: q('pause'),
      clear: q('clear'),
      copy: q('copy'),
      close: q('close'),
      ignoreRt: q('ignoreRt'),
      includeSim: q('includeSim'),
      connectHint: q('connectHint'),
      empty: q('empty'),
      tbody: q('tbody'),
    };

    const log = createLog(300);
    let portName = '';
    let open = false;
    let copyTimer = null;

    function setOpen(next) {
      open = !!next;
      section.hidden = !open;
      if (toggleBtn) toggleBtn.setAttribute('aria-pressed', String(open));
    }

    function updateMeta() {
      el.count.textContent = String(log.state.total);
      el.filtered.textContent = String(log.state.filtered);
      el.filtered.parentElement.hidden = !log.state.ignoreRealtime && log.state.filtered === 0;
      el.pause.textContent = log.state.paused ? '继续' : '暂停';
      el.pause.setAttribute('aria-pressed', String(log.state.paused));
      el.copy.disabled = log.state.entries.length === 0;
      el.clear.disabled = log.state.total === 0 && log.state.filtered === 0;
      el.empty.hidden = log.state.entries.length > 0;
      if (portName) {
        el.status.textContent = '已监听：' + portName;
        el.status.classList.add('on');
        if (el.connectHint) el.connectHint.hidden = true;
      } else {
        el.status.textContent = '未连接 MIDI 输入端口';
        el.status.classList.remove('on');
        if (el.connectHint) el.connectHint.hidden = false;
      }
    }

    function makeRow(e) {
      const tr = document.createElement('tr');
      const cells = [
        { text: '#' + e.seq, cls: 'num' },
        { text: Number(e.timeStamp || 0).toFixed(1), cls: 'num' },
        { text: e.deltaMs === null ? '—' : '+' + e.deltaMs.toFixed(1), cls: 'num' },
        { text: e.hex, cls: 'midiHex' },
        { text: e.len + 'B', cls: 'num' },
        { text: e.kind, cls: 'midiKind kind-' + e.kind.toLowerCase() },
        { text: e.channel === null ? '—' : 'ch ' + e.channel, cls: 'num' },
        { text: e.summary, cls: 'summaryCell' },
      ];
      for (const c of cells) {
        const td = document.createElement('td');
        td.textContent = c.text;
        if (c.cls) td.className = c.cls;
        tr.append(td);
      }
      return tr;
    }

    function appendToDom(entry) {
      el.tbody.prepend(makeRow(entry));
      while (el.tbody.children.length > 300) {
        el.tbody.lastElementChild.remove();
      }
    }

    function pushRaw(bytes, timeStamp, source) {
      const entry = log.push(bytes, timeStamp, source || portName || 'MIDI');
      if (entry) appendToDom(entry);
      updateMeta();
    }

    function pushSimulated(note, timeStamp) {
      if (!el.includeSim || !el.includeSim.checked) return;
      pushRaw(new Uint8Array([0x90, note & 0x7f, 80]), timeStamp, '模拟琴键');
    }

    function setPort(name) {
      portName = name || '';
      updateMeta();
    }

    if (toggleBtn) {
      toggleBtn.addEventListener('click', () => setOpen(!open));
    }
    if (el.close) {
      el.close.addEventListener('click', () => setOpen(false));
    }
    if (el.connectHint && connectBtn) {
      el.connectHint.addEventListener('click', () => connectBtn.click());
    }
    el.pause.addEventListener('click', () => {
      log.state.paused = !log.state.paused;
      updateMeta();
    });
    el.clear.addEventListener('click', () => {
      log.clear();
      el.tbody.replaceChildren();
      updateMeta();
    });
    el.ignoreRt.addEventListener('change', () => {
      log.state.ignoreRealtime = el.ignoreRt.checked;
      updateMeta();
    });
    el.copy.addEventListener('click', async () => {
      const text = log.toText();
      try {
        await navigator.clipboard.writeText(text);
        el.copy.textContent = '已复制';
      } catch {
        const ta = document.createElement('textarea');
        ta.value = text;
        ta.style.position = 'fixed';
        ta.style.opacity = '0';
        document.body.append(ta);
        ta.select();
        document.execCommand('copy');
        ta.remove();
        el.copy.textContent = '已复制';
      }
      clearTimeout(copyTimer);
      copyTimer = setTimeout(() => { el.copy.textContent = '复制日志'; }, 1500);
    });

    updateMeta();
    return { pushRaw, pushSimulated, setPort, setOpen, log };
  }

  root.InkMidiMonitor = {
    noteName,
    formatHex,
    parseMidiMessage,
    createLog,
    mount,
  };
})(globalThis);
