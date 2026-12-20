(function(root){
  'use strict';
  const {sorted}=root.InkCompare||require('./compare.js');
  const chars='CDEFGAB', offsets=[0,2,4,5,7,9,11];
  const each=(el,n)=>Array.from(el?.children||[]).filter(x=>x.localName===n);
  const one=(el,n)=>each(el,n)[0];
  const val=(el,n,f='')=>one(el,n)?.textContent.trim()||f;
  const durationValues=[4,3,2,1.5,1,.75,.5,.375,.25];
  function writtenDuration(note,fallback) {
    const type=val(note,'type'),dots=each(note,'dot').length;
    const base={whole:4,half:2,quarter:1,eighth:.5,'16th':.25}[type];
    return typeof base==='number' && dots<=1 ? base*(dots?1.5:1) : fallback;
  }
  function pitchOf(n,flats=false) {
    const ix=(flats?[0,1,1,2,2,3,4,4,5,5,6,6]:[0,0,1,1,2,3,3,4,4,5,5,6])[n%12];
    return {n,step:(Math.floor(n/12)-1)*7+ix,alter:n%12-offsets[ix]};
  }
  function written(p) {
    return chars[p.step%7]+(['♭','','♯'][p.alter+1])+Math.floor(p.step/7);
  }
  const barName=({pickup,label,id})=>pickup?'弱起':'第 '+(label??id+1)+' 小节';
  const barCount=(count,pickup)=>pickup?(count===1?'弱起':'弱起 + '+(count-1)+' 小节'):count+' 小节';
  // Fifths describe the printed key signature. A MusicXML pitch already
  // includes its alteration, so the signature must never transpose it.
  function keyAlter(fifths,step) {
    const order=fifths<0?'BEADGCF':'FCGDAEB';
    return order.indexOf(chars[step%7])<Math.abs(fifths) ? Math.sign(fifths) : 0;
  }
  function accidentalFor(p,fifths=0,inMeasure=false) {
    // Only an isolated practice prompt needs to restate a sign already
    // in effect. Explicit cautionary signs always belong on the page.
    if(inMeasure && p.implied)return null;
    return p.accidental || p.natural || p.restate || p.alter!==keyAlter(fifths,p.step) ? p.alter : null;
  }
  // Decide once for each staff of the complete measure, before splitting
  // into pages. The same key keeps its position through a chord and a solo.
  function octaveShift(sign,pitches) {
    const steps=pitches.map(p=>p.step-(sign==='G'?34:22));
    const high=Math.max(...steps),low=Math.min(...steps);
    if(high>=19 && low>=9)return 2;
    if(high>=10 && low>=0)return 1;
    if(low<=-19 && high<=-9)return -2;
    if(low<=-10 && high<=0)return -1;
    return 0;
  }
  // In MusicXML "down" moves the printed heads down from sounding pitch.
  // Apply marks in musical time, independently of the order of the staves
  // around a backup. If the score has marks, leave unmarked passages alone.
  function applyOctaves(bars,marks) {
    if(!marks.some(row=>row.length))return;
    for(const [staff,row] of marks.entries()) {
      row.sort((a,b)=>a.time-b.time);
      let current=null,i=0;
      function advance(to) {
        while(i<row.length && row[i].time<=to+1e-6) {
          const mark=row[i++];
          if(mark.type==='stop' || mark.type==='continue') {
            if(mark.id!==current?.id)mark.invalid('的八度线缺少对应起点。');
            if(mark.type==='stop')current=null;
          } else {
            if(current)mark.invalid('同一谱表有重叠的八度线。');
            current=mark;
          }
        }
      }
      for(const bar of bars)for(const item of bar.parts[staff]?.items||[]) {
        advance(bar.start+(item.anchor??item.at));
        item.octaves=current?.shift??0;
      }
      advance(Infinity);
      if(current)current.invalid('开始的八度线缺少终点。');
    }
  }
  function xmlRoot(src) {
    if(src.length>6e6 || /<!ENTITY/i.test(src)) throw Error('谱面过大或含自定义 XML 实体。');
    const d=new DOMParser().parseFromString(src,'application/xml');
    if(d.querySelector('parsererror'))throw Error('XML 无法解析，请重新导出 MusicXML。');
    return d.documentElement;
  }
  function makeScore(title,bars,tempo) {
    const lines=[],pages=[],events=[];
    const grand=bars.some(bar=>bar.parts.length===2);
    for (const bar of bars) {
      for(const part of bar.parts) {
        // Remember the full measure's voice order across a display page turn.
        part.voices=[...new Set(part.items.map(g=>g.voice))];
        const shift=octaveShift(part.sign,part.items.flatMap(g=>g.pitches.filter(p=>!p.held)));
        for(const g of part.items)g.octaves??=shift;
      }
      const positions=sorted(bar.parts.flatMap(p=>p.items.map(x=>x.at)));
      if(!positions.length) positions.push(0);
      let start=0;
      while(start<positions.length) {
        let stop=start, width=0;
        while(stop<positions.length) {
          const at=positions[stop];
          const dense=bar.parts.some(p=>p.items.some(g=>g.at===at && g.pitches.some(v=>accidentalFor(v,p.fifths,true)!==null)));
          const layered=bar.parts.some(part=>part.voices.length>1 &&
            part.items.filter(g=>g.at===at && !g.hidden).length>1);
          const w=(dense?24:18)+(layered?10:0);
          if(width+w>144 && stop>start)break;
          width+=w;stop++;
        }
        // Give a dense second half enough context. Avoid leaving a single
        // isolated eighth on the next page when two voices need more room.
        if(stop<positions.length && positions.length-stop<=2 && bar.parts.some(p=>p.voices.length>1)){
          const middle=Math.ceil((start+positions.length)/2);
          const split=positions.findIndex((at,i)=>i>=middle && i<=stop && Number.isInteger(at*bar.den/4));
          stop=split<0?Math.min(middle,stop):split;
        }
        const columns=positions.slice(start,stop);
        const line={...bar,index:lines.length,columns,first:start===0,last:stop===positions.length,events:[],
          parts:bar.parts.map(p=>({...p,items:p.items.filter(x=>columns.includes(x.at))}))};
        for(const at of columns) {
          const items=bar.parts.flatMap((p,staff)=>p.items.filter(g=>g.at===at).map(g=>({g,staff})));
          // A tie's stop has a written head, but it is not a fresh key press.
          // Keep the distinct written voices even for a unison. Only the key
          // set used by playback and the two matchers is unique per onset.
          const notes=items.flatMap(({g,staff})=>g.pitches.filter(p=>!p.held).map(p=>({...p,staff,voice:g.voice})));
          if(!notes.length)continue;
          const anchor=items[0].g.anchor;
          const beat=1+((bar.pickupOffset||0)+(anchor??at))*bar.den/4;
          const event={line:line.index,bar:bar.id,label:bar.label,at,beat,time:bar.start+at,
                       pitches:notes,notes:sorted(notes.map(v=>v.n))};
          if(bar.pickup)event.pickup=true;
          if(anchor!==undefined)event.grace=true;
          events.push(event);line.events.push(event);
        }
        lines.push(line);start=stop;
      }
    }
    if(!events.length)throw Error('乐谱里没有可弹奏的音。');
    const size=grand?1:2;
    for(let k=0;k<lines.length;k+=size){
      const group=lines.slice(k,k+size);
      pages.push({lines:group,events:group.flatMap(x=>x.events)});
    }
    return {title,tempo,lines,pages,events,grand};
  }
  // Grace notes have no duration in the XML clock. Give them separate display
  // and audition slots just before the written beat, leaving both hands and
  // every measured onset at the exact original position.
  function placeGraces(groups,previous,invalid) {
    const items=groups.flat();
    if(!items.some(g=>g.grace))return;
    const anchors=sorted(items.map(g=>g.at));
    for(const at of anchors) {
      const runs=new Map();
      for(const g of items)if(g.grace && g.at===at) {
        const key=g.staff+'/'+g.voice;
        if(!runs.has(key))runs.set(key,[]);
        runs.get(key).push(g);
      }
      const count=Math.max(0,...Array.from(runs.values(),run=>run.length));
      if(count) {
        const main=items.some(g=>g.at===at && !g.grace && g.pitches.some(p=>!p.held));
        if(!main)invalid('的倚音后没有对应的主音。');
        const spacing=Math.min(1/8,(at-previous)/(count+1));
        for(const run of runs.values())run.forEach((g,i)=>{
          g.anchor=at;
          g.at=at-(run.length-i)*spacing;
        });
      }
      previous=at;
    }
  }
  function readXml(src,fileTitle='练习曲') {
    const doc=xmlRoot(src);
    if(doc.localName!=='score-partwise')throw Error('请选择按声部保存的 MusicXML（score-partwise）。');
    const parts=each(doc,'part');
    if(parts.length!==1)throw Error('请选择单个钢琴声部，可包含高低音两行。多乐器请先分谱。');
    const title=val(one(doc,'work'),'work-title')||val(doc,'movement-title')||fileTitle;
    let divisions=1,num=4,den=4,clock=0,staves=1,bpm=0;
    const clefs=['G','F'],fifths=[0,0],marks=[[],[]],bars=[],ties=new Map();
    let lastPosition=-Infinity;
    const measures=each(parts[0],'measure');
    if(measures.length>1500) throw Error('请截取不超过 1500 小节的片段。');
    for(const m of measures){
      const label=(m.getAttribute('number')||String(bars.length+1)).slice(0,8);
      function invalid(msg){throw Error('第 '+label+' 小节'+msg);}
      let at=0,end=0,prior=null;
      const groups=[[],[]];
      for(const e of m.children) {
        const tag=e.localName;
        if(tag==='attributes'){
          if(at && (one(e,'time')||one(e,'clef')||one(e,'key')))invalid('有小节内换拍、换调号或换谱号，请分段。');
          const time=one(e,'time');
          if(time){num=Number(val(time,'beats'));den=Number(val(time,'beat-type'));}
          divisions=Number(val(e,'divisions',divisions));
          staves=Number(val(e,'staves',staves));
          if(!(divisions>0 && divisions<=1e7 && num>=1 && num<=32 && [1,2,4,8,16,32].includes(den)))invalid('的拍号或时值不支持。');
          if(![1,2].includes(staves)||one(e,'transpose'))invalid('只支持未移调的单、双行钢琴谱。');
          for(const key of each(e,'key')) {
            const staff=Number(key.getAttribute('number')||0);
            const count=Number(val(key,'fifths',NaN));
            if(![0,1,2].includes(staff)||!Number.isInteger(count)||Math.abs(count)>7)
              invalid('的调号不支持，请使用普通升降调号。');
            if(staff)fifths[staff-1]=count;
            else fifths.fill(count);
          }
          for(const c of each(e,'clef')) {
            const k=Number(c.getAttribute('number')||1)-1, sign=val(c,'sign');
            const canonical=sign==='G'?2:4;
            if(![0,1].includes(k)||!['G','F'].includes(sign)||Number(val(c,'line',canonical))!==canonical||Number(val(c,'clef-octave-change',0)))invalid('仅支持常用高音、低音谱号。');
            clefs[k]=sign;
          }
        } else if(tag==='direction' || tag==='sound') {
          const sound=tag==='sound'?e:one(e,'sound');
          const speed=Number(sound?.getAttribute('tempo'));
          if(!bpm && speed>=20 && speed<=300)bpm=Math.round(speed);
          for(const dir of each(e,'direction-type'))for(const mark of each(dir,'octave-shift')) {
            const staff=Number(val(e,'staff',1))-1,type=mark.getAttribute('type');
            const size=Number(mark.getAttribute('size')||8),id=Number(mark.getAttribute('number')||1);
            const time=clock+at+Number(val(e,'offset',0))/divisions;
            if(![0,1].includes(staff)||!['up','down','stop','continue'].includes(type)||
                ![8,15].includes(size)||!Number.isInteger(id)||id<1||!Number.isFinite(time)||time<0)
              invalid('的八度线格式不支持。');
            marks[staff].push({time,id,type,shift:(type==='down'?1:-1)*(size===8?1:2),invalid});
          }
        } else if(['backup','forward','note'].includes(tag)) {
          const d=Number(val(e,'duration'))/divisions;
          if(tag!=='note'){
            if(!(d>0 && d<1e4))invalid('的声部时间有误。');
            at+=tag==='backup'?-d:d;at=Math.round(at*1e6)/1e6;
            if(at<0)invalid('的声部时间超出范围。');
            end=Math.max(end,at);prior=null;continue;
          }
          const staff=Number(val(e,'staff',1))-1;
          if(![0,1].includes(staff))invalid('超过两个谱表。');
          staves=Math.max(staves,staff+1);
          if(groups[staff].length>=128)invalid('音符过密，请分成短句。');
          if(one(e,'time-modification'))invalid('有暂不支持的连音组，请先导出简化谱。');
          const rest=one(e,'rest'),fullRest=rest?.getAttribute('measure')==='yes';
          const grace=!!one(e,'grace');
          if(grace && (rest||one(e,'duration')))invalid('的倚音格式不支持。');
          if(!grace && (!Number.isFinite(d)||d<=0||d>64||(!fullRest && !durationValues.includes(d))))invalid('有不支持的音符时值。');
          const chord=one(e,'chord'),voice=val(e,'voice',chord && prior ? prior.voice : '1');
          let item;
          if(chord) {
            if(!prior || prior.staff!==staff || prior.voice!==voice || prior.grace!==grace ||
               d>prior.d || prior.rest || rest)invalid('和弦声部或时值不一致。');
            item=prior;
          } else {
            item={at,d,staff,voice,stem:val(e,'stem'),pitches:[],rest:!!rest,fullRest,grace};
            if(rest && e.getAttribute('print-object')==='no')item.hidden=true;
            groups[staff].push(item);
            at+=d;end=Math.max(end,at);prior=item;
          }
          if(!rest){
            const p=one(e,'pitch'), ix=chars.indexOf(val(p,'step','?')),oct=Number(val(p,'octave',NaN)),alt=Number(val(p,'alter',0));
            if(ix===-1 || !Number.isInteger(oct) || ![-1,0,1].includes(alt))invalid('有无法显示的音高。');
            const n=(oct+1)*12+offsets[ix]+alt,step=oct*7+ix;
            // Ledger lines affect drawing only. Retain the written note,
            // original staff and absolute MIDI pitch for all 88 piano keys.
            const label=chars[ix]+['♭','','♯'][alt+1]+oct;
            if(n<21 || n>108)invalid('的 '+label+'（MIDI '+n+'）超出钢琴音域 A0–C8。');
            const accidental=val(e,'accidental');
            const pch={n,step,alter:alt,natural:accidental==='natural' && alt===0};
            if(accidental)pch.accidental=accidental;
            // A shorter chord member shares its onset with the first note.
            // Its sound length and printed value may differ (e.g. a dotted
            // head played shorter). Neither advances the part cursor.
            if(chord && d!==item.d) {
              pch.duration=d;
              pch.writtenDuration=writtenDuration(e,d);
              pch.stem=val(e,'stem',item.stem);
            }
            const types=new Set([...each(e,'tie'),...each(one(e,'notations'),'tied')].map(t=>t.getAttribute('type')));
            if(types.size) {
              const key=staff+'/'+voice+'/'+n;
              if(grace)invalid('有带延音线的倚音，请先简化。');
              if(types.has('stop')||types.has('continue')) {
                if(!ties.has(key)||Math.abs(ties.get(key)-(clock+item.at))>1e-5)
                  invalid('的 '+label+' 延音线缺少相邻的起音。');
                ties.delete(key);
                pch.held=true;
              }
              if(types.has('start')||types.has('continue')) {
                ties.set(key,clock+item.at+d);
                pch.tieStart=true;
              }
            }
            item.pitches.push(pch);
          }
        }
      }
      placeGraces(groups,lastPosition-clock,invalid);
      const parts=groups.slice(0,staves).map((items,h)=>{
        // A backup rewinds the part cursor. Each voice has its own duration
        // and ties, while the accidental context belongs to the entire staff.
        const ends=new Map(),state=new Map();
        for(const g of items.sort((a,b)=>a.at-b.at)) {
          if(!g.grace && g.at<(ends.get(g.voice)??0)-1e-6)
            invalid('同一谱表的声部 '+g.voice+' 内有重叠的音符。');
          if(g.pitches.length>5)invalid('同一谱表的和弦超过 5 个音。');
          for(const p of g.pitches){
            if(!p.accidental && state.get(p.step)===p.alter && p.alter!==keyAlter(fifths[h],p.step))p.implied=true;
            p.natural ||= !!state.get(p.step)&&!p.alter;
            if(state.has(p.step) && state.get(p.step)!==p.alter)p.restate=true;
            state.set(p.step,p.alter);
          }
          if(!g.grace)ends.set(g.voice,g.at+g.d);
          lastPosition=Math.max(lastPosition,clock+g.at);
        }
        return {sign:clefs[h],fifths:fifths[h],items};
      });
      bars.push({id:bars.length,label,start:clock,num,den,parts,duration:end,implicit:m.getAttribute('implicit')});
      clock+=end||num*4/den;
    }
    // The pickup occupies the tail of its written meter, without introducing
    // silence into playback. An unmarked short excerpt alone is ambiguous.
    const [first,next]=bars;
    if(first && first.duration>0 && first.duration<first.num*4/first.den &&
        (first.implicit==='yes' || first.label==='0' ||
         (first.implicit!=='no' && next && next.num===first.num && next.den===first.den &&
          next.duration===first.num*4/first.den))) {
      first.pickup=true;
      first.pickupOffset=first.num*4/first.den-first.duration;
    }
    applyOctaves(bars,marks);
    return makeScore(title,bars,bpm||80);
  }
  async function extractScore(bytes) {
    const view=new DataView(bytes.buffer,bytes.byteOffset,bytes.byteLength);
    const u16=p=>view.getUint16(p,true),u32=p=>view.getUint32(p,true);
    const utf=new TextDecoder();
    let pos=bytes.length-22;
    while(pos>=Math.max(0,bytes.length-65557) && u32(pos)!==0x06054b50)pos--;
    if(pos<0 || u32(pos)!==0x06054b50)throw Error('MXL 文件目录不完整。');
    const entries=new Map(),count=u16(pos+10);
    pos=u32(pos+16);
    for(let k=0;k<count;k++){
      if(u32(pos)!==0x02014b50)throw Error('MXL 目录无效。');
      const size=u16(pos+28),name=utf.decode(bytes.subarray(pos+46,pos+46+size));
      entries.set(name,{offset:u32(pos+42),method:u16(pos+10),len:u32(pos+20),size:u32(pos+24)});
      pos+=46+size+u16(pos+30)+u16(pos+32);
    }
    async function open(name) {
      const e=entries.get(name);
      if(!e || u32(e.offset)!==0x04034b50)throw Error('MXL 中找不到乐谱。');
      const start=e.offset+30+u16(e.offset+26)+u16(e.offset+28);
      if(e.size>6000000 || start+e.len>bytes.length)throw Error('MXL 内容过大或不完整。');
      const data=bytes.subarray(start,start+e.len);
      if(e.method===0)return utf.decode(data);
      if(e.method!==8 || typeof DecompressionStream==='undefined')throw Error('请改用未压缩的 .musicxml 文件。');
      const reader=new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw')).getReader();
      const output=new Uint8Array(e.size);
      let used=0;
      while(true){
        const {done,value}=await reader.read();if(done)break;
        if(used+value.length>output.length){await reader.cancel();throw Error('MXL 解压长度不符。');}
        output.set(value,used);used+=value.length;
      }
      if(used!==output.length)throw Error('MXL 文件截断。');
      return utf.decode(output);
    }
    const container=xmlRoot(await open('META-INF/container.xml'));
    return open(one(one(container,'rootfiles'),'rootfile')?.getAttribute('full-path'));
  }
  async function readFile(bytes,title){
    const src=bytes[0]===80&&bytes[1]===75?await extractScore(bytes):new TextDecoder().decode(bytes);
    return readXml(src,title);
  }
  // The card reader limits titles and filenames by UTF-8 bytes, not JS code units.
  const utf8=new TextEncoder();
  function fitBytes(text,limit) {
    let result='';
    for(const ch of text){
      limit-=utf8.encode(ch).length;
      if(limit<0)break;
      result+=ch;
    }
    return result.trimEnd();
  }
  function cardTitle(score) {
    const name=score.title.replace(/[\x00-\x1f\x7f-\x9f]/g,' ').trim()||'练习曲';
    return fitBytes(name+(score.arrangement?' '+score.arrangement:''),96);
  }
  function cardFilename(score) {
    let name=cardTitle(score).replace(/[<>:"/\\|?*]/g,'_').replace(/^[. ]+/,'');
    if(/^(con|prn|aux|nul|com[1-9]|lpt[1-9])(\.|$)/i.test(name))name='_'+name;
    return (fitBytes(name,91).replace(/[. ]+$/,'')||'练习曲')+'.json';
  }
  function exportCard(score) {
    const bpm=score.tempo,measures=[];
    if(!Number.isInteger(bpm)||bpm<20||bpm>300)throw Error('曲谱速度应为 20 到 300 BPM 的整数。');
    // A dense measure may span several display lines. Keep even all-rest measures.
    const first=score.lines[0];
    // Retain both common numbering conventions (0,1,… or 1,2,…) even
    // when the upbeat is split over multiple display lines.
    const fromZero=first?.pickup && (first.label==='0' || score.lines.find(l=>l.id===1)?.label==='1');
    for(const line of score.lines){
      const {id,num,den,parts}=line;
      if(measures[id])continue;
      if(id!==measures.length || id>=1500)throw Error('请截取不超过 1500 小节的片段。');
      if(!Number.isInteger(num)||num<1||num>32||![1,2,4,8,16,32].includes(den))
        throw Error(barName(line)+'的拍号不支持导出。');
      const bar={number:fromZero?id:id+1,time:[num,den],events:[]};
      if(line.pickup)bar.pickup=true;
      // Omitted metadata means the conventional G/F pair and no sharps
      // or flats. Each measure is self-contained, also for a one-bar drill.
      const [top,bottom]=parts.length===1 && parts[0].sign==='F' ? [null,parts[0]] : parts;
      const clefs=(top?.sign||'G')+(bottom?.sign||'F');
      const keys=[top?.fifths??0,bottom?.fifths??0];
      if(!/^[GF]{2}$/.test(clefs)||keys.some(n=>!Number.isInteger(n)||Math.abs(n)>7))
        throw Error(barName(line)+'的谱号或调号无效。');
      if(clefs!=='GF')bar.clefs=clefs;
      if(keys.some(Boolean))bar.fifths=keys;
      measures.push(bar);
    }
    if(!score.events.length)throw Error('乐谱里没有可弹奏的音。');
    for(const {bar,line,at,beat,pitches,grace} of score.events){
      const {events}=measures[bar],{parts}=score.lines[line];
      const where=barName(score.lines[line]);
      const prior=events.at(-1);
      if(events.length>=256||!Number.isFinite(beat)||beat<1||
          (prior && (prior.grace ? beat!==prior.beat : beat<=prior.beat)))
        throw Error(where+'的音组过多或拍点无效。');
      const bassOnly=parts.length===1&&parts[0].sign==='F';
      const right=[],left=[];
      for(const {staff,n} of pitches){
        if(!Number.isInteger(n)||n<21||n>108)throw Error(where+'的音高超出钢琴范围。');
        (bassOnly||staff===1?left:right).push(n);
      }
      const event={beat,right:sorted(right),left:sorted(left)};
      if(!pitches.length||event.right.length>5||event.left.length>5)throw Error(where+'的和弦不支持导出。');
      // The card merges a unison and prefers the upper spelling. Include
      // a spelling string only if MIDI's default sharp names would differ.
      const names=sorted([...right,...left]).map(n=>
        pitches.find(p=>p.n===n && !p.staff) || pitches.find(p=>p.n===n));
      if(names.some(p=>p.alter!=null && p.alter!==pitchOf(p.n).alter)) {
        event.spell=names.map(p=>['b','n','#'][(p.alter??pitchOf(p.n).alter)+1]).join('');
      }
      // Keep explicitly printed reminders even when the key signature
      // would give the same pitch. Bits refer to the sorted, unique keys.
      let courtesy=0;
      names.forEach((p,i)=>{
        if(p.accidental && p.alter===keyAlter(parts[p.staff].fifths??0,p.step))courtesy|=1<<i;
      });
      if(courtesy)event.courtesy=courtesy;
      // A zero pair is significant when the original deliberately keeps
      // ledger lines. Do not let an unrelated wrong key change the notation.
      const octaves=[0,0];
      let wouldShift=false;
      for(const [i,part] of parts.entries()) {
        const notes=pitches.filter(p=>p.staff===i);
        if(!notes.length)continue;
        octaves[bassOnly?1:i]=part.items?.find(g=>g.at===at && g.pitches.some(p=>!p.held))?.octaves??0;
        wouldShift ||= !!octaveShift(part.sign,notes);
      }
      if(wouldShift||octaves.some(Boolean))event.octaves=octaves;
      if(grace)event.grace=true;
      events.push(event);
    }
    if(measures.some(m=>m.events.at(-1)?.grace))throw Error('倚音后缺少同一拍的主音。');
    const json=JSON.stringify({version:1,title:cardTitle(score),bpm,measures});
    if(utf8.encode(json).length>512*1024)throw Error('曲谱超过 512 KiB，请将原谱分段后再导出。');
    return json;
  }
  function demo(grand=false){
    const bars=[[60,62,64,67],[69,67,64,60],[65,64,62,65],[64,62,60,60]].map((notes,id)=>({
      id,label:String(id+1),start:id*4,num:4,den:4,
      parts:[{sign:'G',items:notes.map((n,at)=>({at,d:1,pitches:[pitchOf(n)]}))}]
    }));
    if(grand)bars.forEach((bar,id)=>{
      const bass=[[48,43],[45,48],[41,43],[43,48]][id];
      bar.parts.push({sign:'F',items:bass.map((n,j)=>({at:j*2,d:2,pitches:[pitchOf(n)]}))});
    });
    return {...makeScore('晨光练习曲',bars,80),arrangement:grand?'双手版':'单手版'};
  }
  root.InkScore={readXml,readFile,demo,pitchOf,written,keyAlter,accidentalFor,exportCard,cardFilename,barName,barCount};
  if(typeof module!=='undefined' && module.exports)module.exports=root.InkScore;
})(globalThis);
