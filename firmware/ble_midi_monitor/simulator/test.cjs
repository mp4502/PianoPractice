// Run the exact WebAssembly and sample files embedded in the standalone page.
const assert = require('node:assert/strict');
const {randomFillSync} = require('node:crypto');
const fs = require('node:fs');
const html = fs.readFileSync(process.argv[2], 'utf8');
const assets = JSON.parse(html.match(/^const assets = (.*);$/m)[1]);
const moduleBytes = Buffer.from(assets.wasm, 'base64');
const device = new WebAssembly.Instance(new WebAssembly.Module(moduleBytes), {
  wasi_snapshot_preview1: {
    random_get(ptr,size) {
      randomFillSync(new Uint8Array(device.memory.buffer,ptr,size));
      return 0;
    }
  }
}).exports;
device._initialize();
const frame = () => {
  const ptr = device.frame();
  return Buffer.from(new Uint8Array(device.memory.buffer,ptr,5000));
};
const state = () => {
  const offset = device.state(), data = Buffer.from(device.memory.buffer);
  return JSON.parse(data.toString('utf8',offset,data.indexOf(0,offset)));
};
function tap(x, y = 175) {
  frame(); // hit areas refer to the last view the user could actually see
  assert.equal(device.tap(x, y),1);
  frame();
}

const songs = assets.songs.map((song, index) => {
  const data = Buffer.from(song,'base64');
  new Uint8Array(device.memory.buffer, device.input(), data.length).set(data);
  assert.equal(device.load(index,data.length),1);
  return JSON.parse(data);
});
// The renderer writes high notes one octave down, while the matcher
// still requires the source MIDI pitches. Two grace notes share one beat.
const high = {version:1,title:'Octaves',bpm:92,measures:[{number:1,time:[3,4],events:[
  {beat:1,right:[91,95],left:[]},
  {beat:3,right:[74],left:[],grace:true},
  {beat:3,right:[76],left:[],grace:true},
  {beat:3,right:[78],left:[38]}
]}]};
const highData=Buffer.from(JSON.stringify(high));
new Uint8Array(device.memory.buffer, device.input(),highData.length).set(highData);
assert.equal(device.load(3,highData.length),1);
device.choose(3);
tap(92);
assert.deepEqual(state().octaves,[1,0]);
device.press(79,100);
assert.equal(state().index,0);
assert.equal(state().wrong,79);
assert.deepEqual(state().octaves,[1,0]);
const withOctave=frame();
tap(101,92);
assert(state().unfolded && state().wrong===79 && state().index===0);
assert.deepEqual(state().octaves,[0,0]);
assert(!frame().equals(withOctave));
tap(101,92);
assert(!state().unfolded && frame().equals(withOctave));
device.press(91,300);
device.press(95,315);
assert.equal(state().index,1);
assert.deepEqual(state().octaves,[0,0]);
device.press(74,500);
device.press(76,600);
device.press(38,735);
device.press(78,745);
assert.equal(state().mode,'finished');
const written=Buffer.from(JSON.stringify({version:1,title:'Clefs',bpm:72,measures:[
  {number:1,time:[3,4],clefs:'GG',fifths:[2,2],events:[
    {beat:1,right:[83],left:[71],octaves:[1,0]},
    {beat:2,right:[88],left:[],octaves:[0,0]},
    {beat:3,right:[],left:[70],spell:'b'}
  ]}
]}));
new Uint8Array(device.memory.buffer,device.input(),written.length).set(written);
assert.equal(device.load(3,written.length),1);
assert.equal(device.beginAt(3),0);
assert.equal(device.beginAt(0),1);
assert.deepEqual(state().octaves,[1,0]);
device.press(71,100);
tap(100,94);
assert.equal(state().matched,1);
device.press(83,230);
tap(100,94);
assert.deepEqual(state().octaves,[0,0]);
assert.equal(device.beginAt(2),1);
assert.equal(state().total,1);
assert.equal(state().at,2);
assert.equal(state().matched,0);
device.press(70,340);
assert.equal(state().mode,'finished');
tap(88);
assert.equal(state().at,2);
device.choose(1);
tap(92);
assert.equal(state().mode,'guide');
const initial = frame();
device.press(48,100);
assert.equal(state().matched,1);
assert(!frame().equals(initial));
device.press(66,300);
assert.equal(state().wrong,66);
assert.deepEqual(state().mistakes,[66]);
const comparison = frame();
tap(170,15);
assert(state().plain && !frame().equals(comparison));
tap(112,98);
assert(frame().equals(comparison));
tap(17,14);
tap(164);
assert(frame().equals(comparison));
assert.equal(state().index,0);
device.press(60,500);
assert.equal(state().index,1);
assert.deepEqual(state().mistakes,[]);
device.choose(1);
tap(92);
device.press(66,100);
device.press(48,115);
assert(frame().equals(comparison), 'both attack orders should paint the same comparison');
device.press(50,136);
assert.deepEqual(state().mistakes, [66,50]);
assert(!frame().equals(comparison));
device.press(61,375);
assert.deepEqual(state().mistakes, [61]);
assert.equal(state().matched,1);
device.press(60,9000);
assert.deepEqual(state().mistakes,[]);
assert.equal(state().index,1);
device.choose(1);
tap(169);
const still = frame();
assert.equal(state().mode,'flow');
const groups = songs[1].measures.flatMap(m => m.events);
groups.forEach((group,i) => {
  for (const pitch of group.left.concat(group.right)) {
    if (i===4 && pitch===45) continue;
    device.press(i===2 && pitch===64 ? 66 : pitch, 500*i);
  }
  assert(frame().equals(still));
});
device.press(61,500*groups.length);
tap(161);
assert.equal(state().mode,'report');
assert.equal(state().changes,3);
tap(154);
assert.equal(state().want,64);
assert.equal(state().got,66);
tap(169);
assert.equal(state().want,45);
assert.equal(state().got,255);
tap(96);
assert.equal(state().total,4);
assert.equal(state().at,4);
for (const g of groups.slice(4,8)) {
  for (const pitch of g.right.concat(g.left)) device.press(pitch,1234);
}
assert.equal(state().mode,'finished');
tap(29);
assert.equal(state().mode,'issue');
assert.equal(state().cursor,1);
tap(172);
assert.equal(state().want,255);
assert.equal(state().got,61);
// A zero measure is a valid location in the report. Drilling it must
// stop before the first downbeat, even if the next pitch is identical.
const pickup = Buffer.from(JSON.stringify({version:1,title:'Upbeat',bpm:96,measures:[
  {number:0,time:[4,4],pickup:true,events:[
    {beat:4,right:[67],left:[]},{beat:4.5,right:[69],left:[]}
  ]},
  {number:1,time:[4,4],events:[{beat:1,right:[69],left:[48]}]}
]}));
new Uint8Array(device.memory.buffer,device.input(),pickup.length).set(pickup);
assert.equal(device.load(3,pickup.length),1);
tap(169);
device.press(67,0);
device.press(70,300);
device.press(48,600);
device.press(69,605);
tap(161);
assert.equal(state().changes,1);
tap(154);
assert.equal(state().mode,'issue');
assert.equal(state().want,69);
tap(96);
assert.equal(state().total,2);
device.press(67,900);
device.press(69,1200);
assert.equal(state().mode,'finished');
tap(29);
assert.equal(state().mode,'issue');
// At 120 BPM the 32nds in the second beat arrive inside 68 ms.
const fast = Buffer.from(JSON.stringify({version:1,title:'Triplets',bpm:120,measures:[
  {number:1,time:[4,4],events:[
    {beat:1,right:[60],left:[48],tuplet:[3,2]},
    {beat:1+1/3,right:[62],left:[],tuplet:[3,2]},
    {beat:1+2/3,right:[64],left:[],tuplet:[3,2]},
    {beat:2,right:[65],left:[53],value:[32,0,1]},
    {beat:2.125,right:[67],left:[],value:[32,0,0]},{beat:2.25,right:[69],left:[],value:[4,2,0]}
  ]}
]}));
new Uint8Array(device.memory.buffer,device.input(),fast.length).set(fast);
assert.equal(device.load(3,fast.length),1);
tap(169);
for(const [n,ms] of [[60,0],[48,20],[63,167],[64,333],[65,500],[53,512],[67,563],[69,625]])device.press(n,ms);
tap(161);
assert.equal(state().changes,1);
tap(154);
assert.equal(state().group,1);
assert.equal(state().want,62);
assert.equal(state().got,63);
tap(96);
assert.equal(state().total,6);
for(const n of [48,60,62,64,53,65,67,69])device.press(n,1000);
assert.equal(state().mode,'finished');

// Offline browse, measure jump and metronome work without a connected piano.
device.choose(1);
device.setConnected(0);
assert.equal(state().connected, 0);
tap(35, 126); // 看谱
assert.equal(state().mode, 'browse');
assert.equal(state().index, 0);
assert.equal(state().total, 16);
const b0 = frame();
tap(176, 181); // 下一组
assert.equal(state().index, 1);
assert(!frame().equals(b0));
tap(100, 181); // 纯谱
assert(state().plain);
tap(176, 100); // 纯谱下右边缘翻下一组
assert.equal(state().index, 2);
tap(20, 100); // 纯谱下左边缘翻上一组
assert.equal(state().index, 1);
tap(100, 100); // 退出纯谱
assert(!state().plain);
tap(98, 15); // 跳小节
assert.equal(state().mode, 'jump');
tap(125, 122); // +1 小节
assert.equal(state().jump.measure, 2);
tap(145, 175); // 跳转
assert.equal(state().mode, 'browse');
assert.equal(state().index, 4);
tap(172, 15); // 节拍器
assert.equal(state().mode, 'metronome');
assert.equal(state().metro.bpm, 80);
assert.equal(state().metro.running, 0);
tap(175, 122); // +5 BPM
assert.equal(state().metro.bpm, 85);
tap(160, 16); // 切换拍号 4/4 -> 3/4
assert.equal(state().metro.beats, 3);
tap(140, 175); // 开始
assert.equal(state().metro.running, 1);
tap(40, 175); // 返回看谱页，节拍器保持运行
assert.equal(state().mode, 'browse');
assert.equal(state().metro.running, 1);
tap(18, 15); // 返回练习方式
assert.equal(state().mode, 'lesson');
assert.equal(state().metro.running, 1);

// Pomodoro timer + GitHub-style heatmap flow.
device.setDay(2026, 12, 24);
tap(165, 126); // 番茄钟
assert.equal(state().mode, 'pomo');
assert.equal(state().pomo.focus, 25);
tap(50, 122); // -5 分 -> 20 分
assert.equal(state().pomo.focus, 20);
tap(140, 175); // 开始
assert.equal(state().pomo.running, 1);
for (let t = 2000; t <= 61000; t += 1000) device.tick(t);
assert.equal(state().log.todayMin, 1);
tap(160, 16); // 打卡表
assert.equal(state().mode, 'heatmap');
const hm1 = frame();
device.seedDemoLog();
assert(!frame().equals(hm1));
assert.equal(state().log.todayMin, 35);
assert(state().log.streak >= 4);
tap(25, 16); // 返回番茄钟
assert.equal(state().mode, 'pomo');
tap(40, 175); // 返回练习方式
assert.equal(state().mode, 'lesson');
tap(150, 175); // 选琴恢复连接
assert.equal(state().connected, 1);

// MIDI raw data test monitor flow.
tap(123, 18); // 调试
assert.equal(state().mode, 'midi_mon');
const beforePkts = state().mon.packets;
tap(165, 175); // 重来清空
assert.equal(state().mon.packets, 0);
const monEmpty = frame();
tap(165, 18); // 模拟电脑接收 MIDI
assert.equal(state().mon.relay, 1);
const monRelaying = frame();
assert(!monRelaying.equals(monEmpty));
device.press(60, 1000);
assert.equal(state().mon.packets, 1);
assert.equal(state().mon.count, 1);
assert(!frame().equals(monRelaying));
tap(100, 175); // 暂停
assert.equal(state().mon.paused, 1);
assert.equal(state().mon.relay, 1);
device.press(64, 1200);
assert.equal(state().mon.packets, 1);
tap(100, 175); // 继续
assert.equal(state().mon.paused, 0);
device.press(67, 1300);
assert.equal(state().mon.packets, 2);
tap(165, 18);
assert.equal(state().mon.relay, 0);
tap(165, 18);
device.setConnected(0);
assert.equal(state().mon.relay, 0);
assert.equal(device.tap(165, 18), 0);
device.setConnected(1);
tap(33, 175); // 返回练习方式
assert.equal(state().mode, 'lesson');
assert(beforePkts >= 0);

console.log('Embedded firmware preview ' + assets.version + ' passed');
