const {test}=require('node:test'),assert=require('node:assert/strict');
const fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');

test('score audition releases a 32nd separately from a tied bass, and stop silences both',()=>{
  const voices=[];
  let timer;
  class Engine {
    currentTime=0;
    createGain(){
      const values=[];
      return {connect(){},disconnect(){},values,gain:{
        setValueAtTime(){},setTargetAtTime(){},linearRampToValueAtTime(){},
        exponentialRampToValueAtTime(value,time){values.push(time);}
      }};
    }
    createOscillator(){
      const osc={frequency:{},connect(gain){this.values=gain.values;},
        start(time){this.startTime=time;},stop(time){this.stopTime=time;}};
      voices.push(osc);
      return osc;
    }
  }
  const ctx=vm.createContext({AudioContext:Engine,setTimeout:fn=>{timer=fn;return 1;},clearTimeout:()=>{timer=null;}});
  vm.runInContext(fs.readFileSync(path.join(__dirname,'../audio.js'),'utf8'),ctx);
  const audio=ctx.InkAudio(assert.fail);
  audio.play([[[48,60],0,[2250,62.5]],[[62],62.5,[62.5]]]);
  assert.equal(voices.length,9);
  assert.equal(typeof timer,'function');
  for(const i of [0,1,2]){
    assert.equal(voices[i].values[0],voices[i].startTime+2.25);
    assert.equal(voices[i+3].values[0],voices[i+6].startTime);
    assert.equal(voices[i+6].values[0],voices[i+6].startTime+.0625);
  }
  audio.stop();
  assert(voices.every(v=>v.stopTime===.08));
  audio.play([[[60],0]]);
  assert.equal(voices[9].values.length,1);
  assert(Math.abs(voices[9].stopTime-1.42)<1e-9);
  audio.stop();
});
