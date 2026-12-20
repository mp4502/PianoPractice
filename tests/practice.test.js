const {test}=require('node:test');
const assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path');
const {align,readMidi}=require('../compare.js');
const {demo,written}=require('../score.js');
const {Guide,Take,forBars,problemBars,range}=require('../practice.js');
const song=demo(), grand=demo(true);

test('fast notes keep separate attacks while a real chord and an explicit simulator chord stay together',()=>{
  const take=new Take(42);
  take.press(60,0);take.press(48,42);take.press(62,63);take.press(64,125);
  assert.deepEqual(take.played.map(e=>e.notes),[[48,60],[62],[64]]);
  take.press(65,130,true);take.stack=true;take.press(53,2000,true);
  assert.deepEqual(take.played.at(-1),{notes:[53,65],ms:130});
  take.undo();
  assert.deepEqual(take.played.at(-1),{notes:[65],ms:130});
});

test('step mode waits for the exact octave, advances across pages, handles repeated C4',()=>{
  const step=new Guide(forBars(song,null));
  step.press(48);
  assert.equal(step.index,0);
  assert.equal(step.wrong,48);
  assert.deepEqual(step.pending,[60]);
  for (const event of song.events) {
    assert.equal(step.current,event);
    step.press(event.notes[0]);
    assert.equal(step.wrong,null);
  }
  assert.equal(step.current,undefined);
  assert.equal(step.index,16);
  step.press(64);
  assert.equal(step.errors,1);
  assert.deepEqual(step.pending,[]);
  step.undo();
  assert.deepEqual(step.pending,[60]);
});

test('either hand can start a chord, wrong and duplicate notes do not lose accepted notes',()=>{
  for (const [a,b] of [[48,60],[60,48]]) {
    const step=new Guide(grand.events);
    step.press(a);step.press(a);step.press(65);
    assert.equal(step.index,0);
    assert.deepEqual(step.pending,[b]);
    assert.deepEqual(step.matched,[a]);
    assert.equal(step.wrong,65);
    step.press(b);
    assert.equal(step.index,1);
    assert.deepEqual(step.pending,[62]);
    step.undo();
    assert.equal(step.wrong,65);
    assert.deepEqual(step.pending,[b]);
    step.undo();
    assert.equal(step.errors,0);
    assert.deepEqual(step.matched,[a]);
    step.undo();
    assert.deepEqual(step.matched,[]);
  }
});

test('guided comparisons preserve both hands, timing and undo history',()=>{
  for(const [first,second] of [[66,48],[48,66]]) {
    const step=new Guide(grand.events);
    step.press(first,0);
    step.press(second,68);
    assert.deepEqual(step.matched,[48]);
    assert.deepEqual(step.mistakes,[66]);
    assert.deepEqual(step.pending,[60]);
    step.press(60,40000);
    assert.equal(step.index,1);
    assert.deepEqual(step.mistakes,[]);
    step.undo();
    assert.deepEqual(step.mistakes,[66]);
    assert.deepEqual(step.matched,[48]);
  }
  const step=new Guide(grand.events);
  step.press(66,100);
  step.press(50,160);
  assert.deepEqual(step.mistakes,[66,50]);
  step.press(62,169);
  assert.deepEqual(step.mistakes,[62]);
  step.undo();
  step.press(66,165);
  assert.deepEqual(step.mistakes,[66]);
  step.press(48,301);
  assert.deepEqual(step.mistakes,[]);
  step.undo();
  assert.equal(step.errors,3);
  assert.equal(step.wrong,66);
  for(let i=0;i<11;i++) step.press(70+i,500);
  assert.deepEqual(step.mistakes,[71,72,73,74,75,76,77,78,79,80]);
});

test('a three-note chord needs all three notes, in any order',()=>{
  const step=new Guide([{notes:[48,60,64]}]);
  [60,58,64].forEach(n=>step.press(n));
  assert.deepEqual(step.pending,[48]);
  step.press(48);
  assert.equal(step.index,1);
  assert.equal(step.errors,1);
});

test('continuous mode keeps a complete performance, including extras after the last note',()=>{
  const take=new Take();
  const pitches=song.events.map(e=>e.notes[0]);
  pitches[2]=65;
  [...pitches,75].forEach((n,i)=>take.press(n,i*750));
  assert.equal(take.played.length,17);
  const result=align(song.events,take.played);
  assert.deepEqual(result.issues.map(i=>i.type),['wrong','extra']);
  assert.deepEqual(problemBars(result),[0,3]);
  const drill=forBars(song,problemBars(result));
  assert.deepEqual(drill.map(e=>e.bar),[0,0,0,0,3,3,3,3]);
  take.undo();
  assert.equal(take.played.length,16);
});

test('MIDI chords use timing, quick simulator clicks stay separate unless joined explicitly',()=>{
  const take=new Take();
  take.press(48,0);take.press(60,66);take.press(62,80);
  take.press(64,100,true);take.stack=true;take.press(43,8000,true);
  assert.deepEqual(take.played.map(e=>e.notes),[[48,60],[62],[43,64]]);
  take.undo();
  assert.deepEqual(take.played.at(-1),{notes:[64],ms:100});
});

test('drill is deduplicated by bar ID, including split bars, surplus and rhythm issues',()=>{
  const sample=readMidi(fs.readFileSync(path.join(__dirname,'../examples/practice.mid')));
  const result=align(song.events,sample);
  assert.deepEqual(problemBars(result),[0,1]);
  assert.equal(forBars(song,problemBars(result)).length,8);
  const split={events:song.events.map((e,i)=>({...e,label:'1',line:i}))};
  assert.deepEqual(forBars(split,[2]).map(e=>e.line),[8,9,10,11]);
  const played=song.events.map((e,i)=>({notes:e.notes,ms:750*i+(i===9?121:0)}));
  assert.deepEqual(problemBars(align(song.events,played)),[]);
  assert.deepEqual(problemBars(align(song.events,played,{bpm:80})),[2]);
});

test('note names keep written flats and sharps',()=>{
  assert.equal(written({step:34,alter:-1}),'B♭4');
  assert.equal(written({step:31,alter:1}),'F♯4');
});

test('a single selected measure never previews or compares the adjacent measure',()=>{
  const section=range(song,'bar-1');
  assert.deepEqual(section.pages.map(p=>p.lines.map(l=>l.label)),[['2']]);
  assert.deepEqual(section.events,section.pages[0].events);
  assert.deepEqual(section.events.map(e=>e.notes),[[69],[67],[64],[60]]);
  assert.equal(range(song,'page-1').pages[0],song.pages[1]);
  assert.equal(range(song,'page-1').events.length,8);
  assert.equal(range(song,'all'),song);
  assert.equal(song.pages[0].lines.length,2);
});
