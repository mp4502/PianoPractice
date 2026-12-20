const {test}=require('node:test'),assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {align,groupPlayed,chordWindow,readMidi}=require('../compare.js');
const {demo}=require('../score.js');
const song=demo(), melody=song.pages[0].events;
const take=pitches=>pitches.map((n,j)=>({notes:Array.isArray(n)?n:[n],ms:j*750}));
const edits=(a,b)=>align(a,b).issues.map(d=>[d.type,d.want,d.got]);
const file=s=>fs.readFileSync(path.join(__dirname,'../examples',s));
test('sample score • two pages and 16 correct attacks',()=>{
 assert.equal(song.pages.length,2);
 const midi=readMidi(file('correct.mid'));
 assert.equal(midi.at(-1).ms,11250);
 assert.equal(align(song.events,midi,{bpm:80}).issues.length,0);
});
test('wrong, missing, inserted without shifting later matches',()=>{
 const wrong=readMidi(file('practice.mid'));
 assert.deepEqual(edits(song.events,wrong),[['wrong',64,65],['miss',67,undefined],['extra',undefined,62]]);
 assert.deepEqual(align(song.events,wrong).issues.map(d=>[d.row.anchor.label,d.row.anchor.beat]),[['1',3],['2',2],['2',3]]);
});
test('missing note, first and last omissions, surplus final key',()=>{
 const p=melody.map(e=>e.notes[0]);
 for(let j=0;j<p.length;j++){
   assert.deepEqual(edits(melody,take(p.filter((_,k)=>k!==j))),[['miss',p[j],undefined]]);
   const ins=[...p];ins.splice(j,0,75);
   assert.deepEqual(edits(melody,take(ins)),[['extra',undefined,75]]);
 }
 assert.equal(align(melody,take([...p,77])).issues.length,1);
 assert.equal(align(melody,[]).issues.length,8);
});
test('chords, repeats and partial omissions',()=>{
 assert.deepEqual(groupPlayed([{note:64,ms:30},{note:60,ms:0},{note:67,ms:45},{note:60,ms:50}]).map(e=>e.notes),[[60,64,67],[60]]);
 const score=take([[60,64,67],[62,65]]);
 assert.deepEqual(edits(score,take([[60,67],[62,65,69]])),[['miss',64,undefined],['extra',undefined,69]]);
 assert.deepEqual(edits(score,take([[60,65,67],[62,65]])),[['wrong',64,65]]);
 assert.deepEqual(readMidi(file('hands.mid')).map(v=>v.notes),[[48,60,64],[62],[43,66],[67]]);
});
test('MIDI retains 32nds and simultaneous bass at 120 BPM, without quantizing the clock',()=>{
 const events=[{time:0,notes:[48,60]},{time:.125,notes:[62]},{time:.25,notes:[64]}];
 assert.equal(chordWindow(events,120),42);
 assert.equal(chordWindow(events,60),68);
 assert.equal(chordWindow([{time:0},{time:1/6}],120),56);
 assert.equal(chordWindow([{time:0},{time:1/3}],120),68);
 assert.equal(chordWindow([],120),68);
 // PPQ 480, delta times 0, 0, 60, 60. No tempo event means 120 BPM.
 const data=Buffer.from('4d546864000000060000000101e04d54726b0000001100903050003c503c3e503c405000ff2f00','hex');
 const played=readMidi(data,events);
 assert.deepEqual(played.map(e=>e.ms),[0,62.5,125]);
 assert.deepEqual(played.map(e=>e.notes),events.map(e=>e.notes));
 assert.deepEqual(align(events,played,{bpm:120}).issues,[]);
});
test('two-bar examples keep triplets, quintuplets, 32nds and a double dot in the same clock',()=>{
 const beats=[0,1/3,2/3,1,1.2,1.4,1.6,1.8,2,2.125,2.25,2.375,2.5,3,
    4,5,5.75,6,6+1/6,6+2/6,6.5,6+4/6,6+5/6,7];
 const right=[60,62,64,65,67,69,67,65,64,65,67,69,67,72,72,null,74,76,74,72,71,69,67,60];
 const score=beats.map((time,i)=>({time,notes:[
   ...(Number.isInteger(time)?[[48,53,55,48][time%4]]:[]),...(right[i]?[right[i]]:[])
 ]}));
 const ok=readMidi(file('tuplets.mid'),score);
 assert.deepEqual(align(score,ok,{bpm:120}).issues,[]);
 const wrong=readMidi(file('tuplets-wrong.mid'),score);
 assert.deepEqual(edits(score,wrong),[['wrong',62,63]]);
 assert.equal(align(score,wrong,{bpm:120}).issues[0].row.anchor.time,1/3);
});
test('tempo check is opt-in and anchored to the first aligned onset',()=>{
 const live=take(melody.map(e=>e.notes));live.forEach(e=>e.ms+=890);
 live[1].ms+=121;live[2].ms-=126;live[3].ms+=120;
 assert.equal(align(melody,live).issues.length,0);
 assert.deepEqual(align(melody,live,{bpm:80}).issues.map(v=>[v.type,v.shift]),[['late',121],['early',-126]]);
});
test('invalid and truncated tracks are rejected',()=>{
 assert.throws(()=>readMidi(new Uint8Array([1,2,3,4])));
 assert.throws(()=>readMidi(file('practice.mid').subarray(0,32)));
});
test('SMF running status, velocity zero, tempo change and two tracks',()=>{
 const a=Buffer.from('00ff510307a1208360ff51030b71b000ff2f00','hex');
 const b=Buffer.from('00903c5083603c00003e508360405000ff2f00','hex');
 const track=v=>Buffer.concat([Buffer.from('4d54726b000000','hex'),Buffer.from([v.length]),v]);
 const d=Buffer.concat([Buffer.from('4d546864000000060001000201e0','hex'),track(a),track(b)]);
 assert.deepEqual(readMidi(d).map(e=>[e.ms,e.notes[0]]),[[0,60],[500,62],[1250,64]]);
});
test('two staves align on vertical attacks even when a bass key is absent',()=>{
 const score=demo(true).pages[0].events;
 assert.deepEqual(score.map(e=>e.notes),[[48,60],[62],[43,64],[67]]);
 const play=take([60,62,[45,64],67]);
 assert.deepEqual(edits(score,play),[['miss',48,undefined],['wrong',43,45]]);
});
test('a late first exact note cannot shift a partially correct chord',()=>{
 const score=demo(true).pages[0].events;
 const p=take([60,62,[45,64],67]);p[1].ms+=175;
 assert.deepEqual(align(score,p,{bpm:80}).issues.map(i=>i.type),['miss','late','wrong']);
});
test('MIDI adapter only records positive-velocity Note On events and disconnects',async()=>{
 const vm=require('node:vm'), handlers={}, seen=[];
 const ctrl=id=>({value:'',addEventListener:(ev,cb)=>{handlers[id+ev]=cb;},replaceChildren(){},add(){}});
 const el={midi:ctrl('midi'),inputPort:ctrl('port'),live:ctrl('live')};
 let closed=false,requested=0;
 const port={id:'a',name:'FP-30X',close:async()=>{closed=true;}};
 const midi={inputs:new Map([['a',port]])};
 const context=vm.createContext({navigator:{requestMIDIAccess:async p=>{requested++;assert.equal(p.sysex,false);return midi;}},
  window:{addEventListener(){}},Option:function(){}});
 vm.runInContext(fs.readFileSync(path.join(__dirname,'../device.js'),'utf8'),context);
 context.attachKeyboard(el,(n,t)=>seen.push([n,t]),assert.fail,()=>{});
 assert.equal(requested,0);await handlers.midiclick();assert.equal(el.inputPort.value,'a');
 for(const data of [[144,60,78],[145,64,120],[128,60,64],[144,64,0],[176,64,127]])port.onmidimessage({data,timeStamp:25});
 assert.deepEqual(seen,[[60,25],[64,25]]);
 await handlers.midiclick();assert.equal(port.onmidimessage,null);assert.equal(closed,true);
});

test('grace notes retain pitch checks but cannot anchor or shift a fixed tempo',()=>{
 const score=[{notes:[91],time:-.125,grace:true},{notes:[95],time:0},{notes:[93],time:1}];
 const played=[{notes:[91],ms:0},{notes:[95],ms:350},{notes:[93],ms:1350}];
 assert.deepEqual(align(score,played,{bpm:60}).issues,[]);
 played[0].notes=[79];
 assert.deepEqual(align(score,played,{bpm:60}).issues.map(i=>i.type),['wrong']);
 played[2].ms=1520;
 assert.deepEqual(align(score,played,{bpm:60}).issues.map(i=>i.type),['wrong','late']);
});
