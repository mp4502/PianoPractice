// Build a single offline HTML file. Default compiler is Zig with its WASI libc.
const fs = require('node:fs'), path = require('node:path'), os = require('node:os');
const {execFileSync} = require('node:child_process');
const root = path.resolve(__dirname, '../../..');
const output = path.resolve(process.argv[2] || path.join(root, 'work', 'piano-preview.html'));
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'piano-preview-'));
const read = p => fs.readFileSync(path.resolve(__dirname, p), 'utf8');
const encode = p => fs.readFileSync(path.resolve(__dirname, p)).toString('base64');
try {
  const wasm = path.join(temp, 'preview.wasm');
  const compiler = process.env.WASI_CC || 'zig';
  const sources = ['panel', 'staff', 'card_score', 'guide', 'browse', 'metronome', 'pomodoro', 'practice_log', 'flow', 'ble_midi', 'midi_monitor'].map(n => '../main/' + n + '.c');
  execFileSync(compiler, [
    ...process.env.WASI_CC ? [] : ['cc'], '-target', 'wasm32-wasi', '-mexec-model=reactor',
    '-Oz', '-Wall', '-Wextra', '-Werror', '-I../main', '-Wl,--strip-all', '-Wl,-z,stack-size=131072',
    'preview.c', ...sources, '-o', wasm
  ], {cwd: __dirname, stdio:'inherit'});
  const module = new WebAssembly.Module(fs.readFileSync(wasm));
  for (const i of WebAssembly.Module.imports(module)) {
    if (i.module !== 'wasi_snapshot_preview1' || i.name !== 'random_get') {
      throw Error('Unexpected WASI dependency ' + i.name + '. Use Zig 0.13.0.');
    }
  }
  const assets = {
    version: read('../CMakeLists.txt').match(/PROJECT_VER "([^"]+)"/)[1],
    wasm: encode(wasm),
    songs: ['01','02','03'].map(n => encode('../sdcard/scores/' + n + '.json'))
  };
  // Optional local v1 score for a preselected offline practice page.
  if (process.argv[3]) {
    const data = fs.readFileSync(path.resolve(process.argv[3]));
    if (data.length > 512*1024 || JSON.parse(data.toString('utf8')).version !== 1) throw Error('Expected a v1 card score');
    assets.songs.push(data.toString('base64'));
  }
  const code = ['../../../compare.js','../../../score.js','../../../audio.js','app.js']
    .map(name => read(name)).join('\n');
  const html = read('preview.html.in')
    .replace('/* EMBED */', () => 'const assets = ' + JSON.stringify(assets) + ';\n' + code);
  fs.mkdirSync(path.dirname(output), {recursive:true});
  fs.writeFileSync(output, html);
  console.log(output, Buffer.byteLength(html), 'bytes');
} finally {
  fs.rmSync(temp, {recursive:true, force:true});
}
