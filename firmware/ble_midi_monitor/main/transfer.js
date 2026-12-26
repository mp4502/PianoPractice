// Runs entirely on the device's own origin. Send only v1 JSON after confirmation.
(() => {
  'use strict';
  const el = id => document.getElementById(id);
  const utf8 = new TextEncoder(), limit = 512 * 1024;
  const errors = {
    invalid: '曲谱格式不符合要求，请从谱架网页重新导出。',
    duplicate: '卡中已有这首曲谱，请改名后再传。',
    full: '曲库已达上限，请先用电脑整理 SD 卡。',
    memory: '设备内存不足，请缩短曲谱后再传。',
    size: '曲谱超过 512 KiB，请先分段。',
    session: '本次连接已失效，请重新连接谱架热点并刷新。',
    card: '写卡失败，请检查剩余空间和 SD 卡。'
  };
  let catalog, score, busy = false;

  function message(text, error = false) {
    el('status').textContent = text;
    el('status').classList.toggle('error', error);
  }

  function describe(s) {
    return InkScore.barCount(s.measures,s.pickup) + '　' + s.groups + ' 音组　' + s.bpm + ' BPM';
  }

  function renderLibrary() {
    el('link').textContent = catalog ? '已连接谱架' : '连接中断';
    el('link').classList.toggle('error', !catalog);
    el('tracks').replaceChildren();
    el('count').textContent = catalog ? catalog.songs.length + ' / ' + catalog.limit : '';
    el('empty').hidden = !catalog || catalog.songs.length !== 0;
    if (!catalog) return;
    for (const s of catalog.songs) {
      const row = document.createElement('li'), detail = document.createElement('div');
      const name = document.createElement('b'), meta = document.createElement('small');
      name.textContent = s.title;
      meta.textContent = describe(s);
      detail.append(name, meta);
      row.append(detail);
      el('tracks').append(row);
    }
  }

  function validate() {
    el('reload').disabled = busy;
    el('file').disabled = busy || !catalog || catalog.full;
    el('title').disabled = busy || !score;
    el('send').disabled = true;
    if (!catalog || busy) return;
    if (catalog.full) return message(errors.full, true);
    if (!score) return;
    const title = el('title').value.trim();
    if (!title || /[\x00-\x1f\x7f-\x9f]/.test(title) || utf8.encode(title).length > 96) {
      return message('请填写曲名，最多 32 个汉字或 96 个英文字母。', true);
    }
    if (catalog.songs.some(s => s.title === title)) return message(errors.duplicate, true);
    let body;
    try { body = JSON.stringify({...score, title}); }
    catch { return message(errors.invalid, true); }
    const bytes = utf8.encode(body).length;
    el('size').textContent = (bytes / 1024).toFixed(1) + ' KiB';
    if (bytes > limit) return message(errors.size, true);
    el('send').disabled = false;
    message('');
    return body;
  }

  async function request(path, options, timeout) {
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), timeout);
    try {
      const response = await fetch(path, {...options, signal: controller.signal});
      return {ok: response.ok, data: await response.json()};
    } finally {
      clearTimeout(timer);
    }
  }

  function levelOf(m) {
    return m <= 0 ? 0 : m < 15 ? 1 : m < 30 ? 2 : m < 60 ? 3 : 4;
  }

  function renderStats(stats) {
    const card = el('statsCard');
    if (!card || !stats || !Array.isArray(stats.days)) return;
    card.hidden = false;
    el('mToday').textContent = stats.todayMin + ' 分';
    el('mStreak').textContent = stats.streak + ' 天';
    el('mTotal').textContent = stats.totalMin >= 600
      ? (stats.totalMin / 60).toFixed(1) + ' 时' : stats.totalMin + ' 分';
    el('syncNote').textContent = stats.synced
      ? stats.today + ' · 今日 ' + stats.pomodoros + ' 番茄' : '设备时钟未同步';
    const [y, mo, d] = stats.today.split('-').map(Number);
    const todayDate = new Date(y, mo - 1, d);
    const todayWday = todayDate.getDay();
    const weeks = 16;
    const grid = el('hmGrid');
    grid.replaceChildren();
    for (let col = 0; col < weeks; col++) {
      for (let row = 0; row < 7; row++) {
        const cell = document.createElement('button');
        cell.type = 'button';
        cell.className = 'hm-cell';
        if (col === weeks - 1 && row > todayWday) {
          cell.classList.add('empty');
          grid.append(cell);
          continue;
        }
        const ago = (weeks - 1 - col) * 7 + todayWday - row;
        const mins = stats.days[ago] || 0;
        const dt = new Date(todayDate);
        dt.setDate(todayDate.getDate() - ago);
        const label = dt.getFullYear() + '-' + String(dt.getMonth() + 1).padStart(2, '0') +
          '-' + String(dt.getDate()).padStart(2, '0') + ' · ' + mins + ' 分钟';
        cell.dataset.l = String(levelOf(mins));
        cell.title = label;
        cell.setAttribute('aria-label', label);
        cell.onclick = () => { el('hmTip').textContent = label; };
        grid.append(cell);
      }
    }
  }

  async function syncTimeAndStats() {
    if (!catalog?.token) return;
    const now = new Date();
    try {
      const res = await request('/api/time', {
        method: 'POST',
        headers: {'Content-Type': 'application/json', 'X-Piano-Session': catalog.token},
        body: JSON.stringify({
          year: now.getFullYear(), month: now.getMonth() + 1, day: now.getDate(),
          hour: now.getHours(), min: now.getMinutes(), sec: now.getSeconds()
        })
      }, 6000);
      if (res.ok) renderStats(res.data);
    } catch {
      try {
        const res = await request('/api/stats', {cache: 'no-store'}, 6000);
        if (res.ok) renderStats(res.data);
      } catch {}
    }
  }

  async function reload() {
    if (busy) return;
    busy = true;
    message('');
    validate();
    try {
      const response = await request('/api/library', {cache: 'no-store'}, 10000);
      if (!response.ok) throw Error();
      catalog = response.data;
    } catch {
      catalog = null;
      message('请连接墨水屏上的热点，再点「刷新曲库」。', true);
    }
    renderLibrary();
    if (catalog) await syncTimeAndStats();
    busy = false;
    validate();
  }

  function resetFile() {
    score = null;
    el('file').value = '';
    el('title').value = '';
    el('size').textContent = '';
    el('details').hidden = true;
    el('pick').textContent = '选择乐谱';
  }

  async function select(file) {
    if (!file || el('file').disabled) return;
    resetFile();
    busy = true;
    message('正在读取…');
    validate();
    try {
      const json = /\.json$/i.test(file.name);
      if (!json && !/\.(musicxml|xml|mxl)$/i.test(file.name)) throw Error('请选择 MusicXML、MXL 或谱架 JSON 文件。');
      if (file.size > (json ? limit : 6e6)) throw Error(json ? errors.size : '源文件过大，请截取较短的片段。');
      const bytes = new Uint8Array(await file.arrayBuffer());
      const doc = json ? JSON.parse(new TextDecoder('utf-8', {fatal: true}).decode(bytes))
        : JSON.parse(InkScore.exportCard(await InkScore.readFile(bytes, file.name.replace(/\.[^.]+$/, ''))));
      if (doc?.version !== 1 || typeof doc.title !== 'string' || !Number.isInteger(doc.bpm) ||
          !Array.isArray(doc.measures) || !doc.measures.every(m => Array.isArray(m.events))) {
        throw Error(errors.invalid);
      }
      const groups = doc.measures.reduce((n, m) => n + m.events.length, 0);
      if (!groups) throw Error(errors.invalid);
      el('title').value = doc.title;
      el('info').textContent = describe({measures: doc.measures.length, pickup: doc.measures[0].pickup, groups, bpm: doc.bpm});
      el('pick').textContent = '换一份乐谱';
      el('details').hidden = false;
      score = doc;
    } catch (e) {
      message(e instanceof SyntaxError || e instanceof TypeError ? errors.invalid : e.message, true);
    }
    busy = false;
    validate();
  }

  el('form').addEventListener('submit', async event => {
    event.preventDefault();
    const body = validate();
    if (!body) return;
    busy = true;
    validate();
    message('正在写入并核对 SD 卡，请保持连接…');
    try {
      const response = await request('/api/scores', {
        method: 'POST', body,
        headers: {'Content-Type': 'application/json', 'X-Piano-Session': catalog.token}
      }, 45000);
      const result = response.data;
      if (response.ok) {
        const title = el('title').value.trim();
        catalog = result;
        resetFile();
        renderLibrary();
        message('《' + title + '》已存入 SD 卡。' + (catalog.full ? '曲库已满。' : ''));
      } else {
        if (result.error === 'session') catalog = null;
        if (result.error === 'full') catalog.full = true;
        message(errors[result.error] || '传谱失败，请刷新曲库后重试。', true);
      }
    } catch {
      catalog = null;
      message('未收到写卡结果，请先刷新曲库确认是否已保存。', true);
    }
    if (!catalog) renderLibrary();
    const status = el('status').textContent, failed = el('status').classList.contains('error');
    busy = false;
    validate();
    message(status, failed);
  });
  el('reload').addEventListener('click', reload);
  el('title').addEventListener('input', validate);
  el('file').addEventListener('change', e => select(e.target.files[0]));
  for (const type of ['dragover', 'dragleave', 'drop']) {
    el('drop').addEventListener(type, e => {
      e.preventDefault();
      el('drop').classList.toggle('over', type === 'dragover' && !el('file').disabled);
      if (type === 'drop') select(e.dataTransfer.files[0]);
    });
  }
  reload();
})();
