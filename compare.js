/* Score and performance events carry a sorted array of MIDI note numbers.
   Each edit operates on an onset, not an individual piano key. */
(function (root) {
  'use strict';
  const alpha = ['C','C♯','D','D♯','E','F','F♯','G','G♯','A','A♯','B'];
  const name = n => alpha[n % 12] + (Math.floor(n/12) - 1);
  const sorted = a => [...new Set(a)].sort((x,y) => x-y);
  // Keep consecutive fast attacks distinct. Allow up to two thirds of
  // the shortest gap in this take, capped at the normal chord tolerance.
  function chordWindow(events,bpm) {
    let windowMs=68;
    if(!(bpm>0))return windowMs;
    for(let i=1;i<events.length;i++) {
      const gap=events[i].time-events[i-1].time;
      if(gap>0)windowMs=Math.min(windowMs,Math.round(gap*40000/bpm));
    }
    return windowMs;
  }
  function groupPlayed(keys, windowMs=68) {
    const result=[];
    for (const {note,ms,separate} of keys.slice().sort((a,b)=>a.ms-b.ms)) {
      const last=result.at(-1);
      if (last && !separate && ms-last.ms <= windowMs && !last.notes.includes(note)) {
        last.notes=sorted([...last.notes,note]);
      } else result.push({notes:[note],ms});
    }
    return result;
  }
  function changes(a,b) {
    const missing=a.filter(n=>!b.includes(n)), extra=b.filter(n=>!a.includes(n));
    const out=[];
    while(missing.length && extra.length){
      let x=0, y=0, best=Infinity;
      missing.forEach((p,i)=>extra.forEach((q,j)=>{
        if(Math.abs(p-q)<best) {best=Math.abs(p-q);x=i;y=j;}
      }));
      out.push({type:'wrong',want:missing.splice(x,1)[0],got:extra.splice(y,1)[0]});
    }
    missing.forEach(want=>out.push({type:'miss',want}));
    extra.forEach(got=>out.push({type:'extra',got}));
    return out;
  }
  function align(score, played, options={}) {
    const m=score.length, n=played.length, stride=n+1;
    if(!m) throw Error('这一段没有需要弹奏的音符。');
    if((m+1)*stride>5e6 || n>5000 || m>5000) throw Error('片段太长，请按乐句分段对比。');
    // Minimum edit cost. For equally good paths preserve matching pitches,
    // then prefer nearby positions. Only the traceback uses a full matrix.
    const moves=new Uint8Array((m+1)*stride);
    let prev=new Float64Array(stride), cur=new Float64Array(stride);
    const cost=100000;
    for(let j=1;j<=n;j++){prev[j]=prev[j-1]+played[j-1].notes.length*cost;moves[j]=2;}
    for(let i=1;i<=m;i++){
      const a=score[i-1].notes;
      cur[0]=prev[0]+a.length*cost;moves[i*stride]=1;
      for(let j=1;j<=n;j++){
        const b=played[j-1].notes;
        let common=0;
        for(const p of a) if(b.includes(p)) common++;
        const delta=Math.max(a.length,b.length)-common;
        let c=prev[j-1]+delta*cost-common*10+Math.min(100,Math.abs(i-j))/10000;
        let move=0;
        const del=prev[j]+a.length*cost, ins=cur[j-1]+b.length*cost;
        if(del<c) {c=del;move=1;}
        if(ins<c){c=ins;move=2;}
        cur[j]=c;moves[i*stride+j]=move;
      }
      [prev,cur]=[cur,prev];
    }
    const rows=[];
    let i=m,j=n;
    while(i||j) {
      const move=moves[i*stride+j];
      const a=move===2?null:score[--i], b=move===1?null:played[--j];
      const anchor=a || score[Math.max(0,i-1)];
      rows.push({a,b,anchor,before:!a && i===0,edits:changes(a?.notes||[],b?.notes||[])});
    }
    rows.reverse();
    const bpm=Number(options.bpm);
    if(bpm>=20 && bpm<=300) {
      const ref=rows.find(r=>r.a && !r.a.grace && r.b);
      if(ref) for(const r of rows) if(r.a && !r.a.grace && r.b) {
        const shift=Math.round((r.b.ms-ref.b.ms) - (r.a.time-ref.a.time)*60000/bpm);
        if(Number.isFinite(shift) && Math.abs(shift)>120) r.edits.push({type:shift<0?'early':'late',shift});
      }
    }
    const issues=[];
    rows.forEach((row,index)=>row.edits.forEach(change=>issues.push({...change,index,row})));
    return {rows,issues};
  }
  // Read an SMF performance, maintaining the global tempo map across tracks.
  function readMidi(bytes,score=[]) {
    const v=new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
    let pos=0, end=bytes.length;
    const requireBytes=n=>{if(n<0 || pos+n>end) throw Error('MIDI 数据不完整。');};
    function byte(){requireBytes(1);return bytes[pos++];}
    function u16(){requireBytes(2);pos+=2;return v.getUint16(pos-2);}
    function u32(){requireBytes(4);pos+=4;return v.getUint32(pos-4);}
    function variable(){
      let n=0;
      for(let k=0;k<4;k++){const x=byte();n=n*128+(x&127);if(!(x&128))return n;}
      throw Error('MIDI 变长数字无效。');
    }
    if(u32()!==0x4d546864) throw Error('请选用标准 MIDI 演奏文件。');
    const length=u32(), format=u16(), tracks=u16(), ppq=u16();
    if(length<6 || format>1 || ppq===0 || ppq&32768 || !tracks)throw Error('支持 MIDI 0、1 型的 PPQ 时间格式。');
    pos=8+length;
    const events=[];
    for(let track=0;track<tracks;track++) {
      end=bytes.length;
      if(u32()!==0x4d54726b)throw Error('MIDI 轨道格式有误。');
      const size=u32();requireBytes(size);end=pos+size;
      let tick=0, running=0;
      while(pos<end) {
        tick+=variable();
        let status=byte();
        if(status<128){
          if(!running)throw Error('MIDI 事件缺少状态字。');
          pos--;status=running;
        }
        if(status===255){
          running=0;
          const type=byte(),len=variable();requireBytes(len);
          if(type===81 && len===3) {
            const us=byte()*65536+byte()*256+byte();
            if(us)events.push({tick,us});
          } else pos+=len;
          if(type===47){pos=end;break;}
        } else if(status===240||status===247){
          running=0;const len=variable();requireBytes(len);pos+=len;
        } else {
          if(status>239)throw Error('无法解析这个 MIDI 事件。');
          running=status;
          const type=status>>4, a=byte(), b=(type===12||type===13)?0:byte();
          if(a>127||b>127)throw Error('MIDI 数据字节无效。');
          if(type===9 && b>0 && (status&15)!==9)events.push({tick,note:a});
        }
        if(events.length>50000)throw Error('演奏文件过长，请先截取片段。');
      }
    }
    let us=500000, prev=0, ms=0,fastest=0;
    const keys=[];
    for(const e of events.sort((a,b)=>a.tick-b.tick)){
      ms+=(e.tick-prev)*us/ppq/1000;prev=e.tick;
      if(e.us)us=e.us;
      else {
        fastest=Math.max(fastest,60000000/us);
        keys.push({note:e.note,ms});
      }
    }
    if(!keys.length)throw Error('MIDI 文件里没有可用的钢琴按键。');
    return groupPlayed(keys,chordWindow(score,fastest));
  }
  root.InkCompare={name,sorted,chordWindow,groupPlayed,align,readMidi};
  if(typeof module!=='undefined' && module.exports)module.exports=root.InkCompare;
})(globalThis);
