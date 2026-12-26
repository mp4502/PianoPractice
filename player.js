(function () {
  'use strict';
  const root=document.getElementById('ink-score');
  const el=Object.fromEntries(Array.from(root.querySelectorAll('[data-id]'),v=>[v.dataset.id,v]));
  const {name,align,readMidi,chordWindow}=globalThis.InkCompare;
  const {demo,readFile,written,exportCard,cardFilename,barName,barCount,beatText,tupletLabel,valueLabel}=globalThis.InkScore;
  const {Guide,Take,forBars,problemBars,range}=globalThis.InkPractice;
  const draw=globalThis.InkEngraver(el.paper);
  const kinds={wrong:'错音',miss:'漏音',extra:'多音',early:'抢拍',late:'拖拍'};
  const fail=message=>{el.exportInfo.hidden=true;el.error.textContent=message;el.error.hidden=false;};
  const clear=()=>{el.exportInfo.hidden=el.error.hidden=true;el.error.textContent='';};
  const audio=globalThis.InkAudio(fail);
  const pomodoro=globalThis.InkPomodoro&&el.pomoSection?globalThis.InkPomodoro.mount(el.pomoSection,el.pomoBadge):null;
  const midiMonitor=globalThis.InkMidiMonitor&&el.midiMonitor?globalThis.InkMidiMonitor.mount(el.midiMonitor,el.midiTest,el.midi):null;
  const state={
    score:null,builtin:true,mode:'step',page:0,selection:null,events:[],guide:null,take:null,
    review:null,drill:false,deck:true,octave:3
  };
  let loadId=0;
  const bpm=()=>Math.round(Math.max(20,Math.min(300,Number(el.bpm.value)||80)));
  const beatMs=()=>60000/bpm();
  const stepping=()=>state.mode==='step';
  const finished=()=>stepping() && !state.guide.current;
  const recording=()=>state.mode==='flow' && state.take.keys.length>0;
  const timing=()=>state.mode==='flow' && el.timing.checked;
  const locationOf=e=>barName(e)+' · 第 '+beatText(e.beat)+' 拍'+(e.grace?'前的倚音':'')+
    (e.tuplet?' · '+tupletLabel(e.tuplet):'');
  const spell=(event,n)=> {
    const p=event.pitches.find(p=>p.n===n);
    return p?written(p):name(n);
  };
  const noteList=(event,notes)=>notes.map(n=>spell(event,n)).join('、');

  function pageOf(event) {
    return state.score.pages.findIndex(p=>p.lines.some(l=>l.index===event.line));
  }
  function start(mode,drill=false) {
    audio.stop();clear();
    state.mode=mode;
    state.drill=drill;
    if (!drill) state.review=null;
    state.selection=range(state.score,el.scope.value);
    state.events=drill?forBars(state.score,state.review.bars):state.selection.events;
    state.page=0;
    state.guide=new Guide(state.events);
    state.take=new Take(chordWindow(state.events,bpm()));
    ensureVisible();
    render();
  }
  function loadScore(score,builtin) {
    state.score=score;
    el.unfold.hidden=!score.lines.some(l=>l.parts.some(p=>p.items.some(g=>g.octaves)));
    el.unfold.setAttribute('aria-pressed','false');
    el.unfold.textContent='展开八度线';
    draw.setUnfolded(false);
    state.builtin=builtin;
    state.octave=score.grand?2:3;
    el.title.textContent=el.title.title=score.title;
    el.arrange.hidden=!builtin;
    el.version.value=score.grand?'grand':'single';
    el.example.hidden=builtin;
    el.bpm.value=score.tempo;
    const count=score.lines.at(-1).id+1;
    el.scope.replaceChildren(new Option('全曲 · '+barCount(count,score.lines[0].pickup),'all'));
    if (score.pages.length>1) {
      const pages=document.createElement('optgroup');pages.label='按谱页练习';
      score.pages.forEach((page,i)=>{
        if (page.events.length) pages.append(new Option('第 '+(i+1)+' 页','page-'+i));
      });
      el.scope.append(pages);
    }
    const bars=document.createElement('optgroup');bars.label='按小节练习';
    const seen=new Set();
    for (const e of score.events) {
      if (seen.has(e.bar)) continue;
      seen.add(e.bar);
      bars.append(new Option(barName(e),'bar-'+e.bar));
    }
    el.scope.append(bars);
    start(state.mode==='flow'?'flow':'step');
  }

  // For the two-hand demo the keyboard includes the bass register.
  const narrow=matchMedia('(max-width: 700px)');
  const span=()=>state.score.grand&&!narrow.matches?3:2;
  const base=(octave=state.octave)=>Math.max(21,12*(octave+1));
  function ensureVisible() {
    state.octave=Math.min(state.octave,8-span());
    if (!stepping() || !el.highlight.checked) return;
    const needed=state.guide.pending;
    const fits=(octave,n)=>n>=base(octave) && n<=base(octave)+span()*12;
    if(needed.every(n=>fits(state.octave,n)))return;
    // Move as little as possible when a high melody is followed by a
    // two-hand attack. Reveal the bass as well whenever both can fit.
    const octaves=Array.from({length:9-span()},(_,i)=>i)
      .sort((a,b)=>Math.abs(a-state.octave)-Math.abs(b-state.octave));
    const all=octaves.find(o=>needed.every(n=>fits(o,n)));
    if(all!==undefined)state.octave=all;
    else if(!needed.some(n=>fits(state.octave,n)))state.octave=octaves.find(o=>fits(o,needed[0]))??state.octave;
  }
  function keyboard() {
    const first=base(),last=first+span()*12;
    el.lower.disabled=state.octave<=0;
    el.higher.disabled=state.octave>=8-span();
    el.octave.textContent=name(first)+' – '+name(last);
    const range=first+'-'+last;
    if (el.keys.dataset.range!==range) {
      el.keys.dataset.range=range;
      el.keys.replaceChildren();
      const count=7*span()+1;
      el.keys.style.setProperty('--count',count);
      let pos=0;
      for (let n=first;n<=last;n++) {
        const key=document.createElement('button'),label=name(n);
        key.type='button';key.dataset.n=n;
        key.setAttribute('aria-label','弹 '+label);
        if (label.includes('♯')) {
          key.className='sharp';
          key.style.left=100*pos/count+'%';
        } else pos++;
        key.textContent=n%12===0?label:label.slice(0,-1);
        key.onclick=()=>{
          if (state.mode==='review'||finished()) return;
          input(n,performance.now(),true);
          key.classList.add('pressed');
          setTimeout(()=>key.classList.remove('pressed'),135);
        };
        el.keys.append(key);
      }
    }
    const hints=stepping() && el.highlight.checked;
    const pending=hints?state.guide.pending:[];
    for (const key of el.keys.children) {
      const n=Number(key.dataset.n);
      key.classList.toggle('wanted',pending.includes(n));
      key.classList.toggle('missed',hints && state.guide.mistakes.includes(n));
    }
    el.hints.hidden=!stepping();
    el.chord.hidden=stepping();
    el.chord.disabled=!recording();
    el.chord.setAttribute('aria-pressed',String(state.take.stack));
    el.undo.disabled=stepping()?!state.guide.history.length:!recording();
    el.keyboard.setAttribute('aria-expanded',String(state.deck));
    el.octaves.hidden=el.tools.hidden=el.keys.hidden=!state.deck;
  }
  function renderGuide() {
    const g=state.guide,e=g.current, pending=g.pending;
    el.measure.textContent=(state.drill?'重练 · ':'')+locationOf(e);
    el.progress.textContent=g.index+' / '+state.events.length+' 组';
    el.bar.max=state.events.length;el.bar.value=g.index;
    el.targetLabel.textContent=g.matched.length?'还需弹':e.grace?'倚音':'应弹';
    el.notes.textContent=pending.map(n=>spell(e,n)).join(' + ');
    el.notes.classList.toggle('many',pending.length>2);
    el.hint.classList.toggle('bad',g.wrong!==null);
    if (g.wrong!==null) {
      const delta=g.wrong-pending[0];
      const how=g.mistakes.length===1 && pending.length===1?
        '，'+(delta>0?'高':'低')+'了 '+Math.abs(delta)+' 个半音':'';
      el.hint.textContent='右边的 '+g.mistakes.map(name).join('、')+' 弹错了'+how+'。'+
        (g.matched.length?'空心音已弹对，只需补弹 ':'请弹 ')+noteList(e,pending)+'。';
    } else if (g.matched.length) {
      el.hint.textContent='已弹对 '+noteList(e,g.matched)+'，不用重复按。';
    } else if (state.drill) {
      el.hint.textContent='只练有差异的 '+state.review.bars.length+' 个小节，弹对后自动前进。';
    } else {
      el.hint.textContent=(e.value?valueLabel(e.value)+'。':'')+(pending.length>1?
        '这组音可以分开按，全部弹对后自动前进。':'弹对后自动进入下一组，弹错时停在当前音。');
    }
    draw.guide(state.score,g);
  }
  function renderRecord() {
    const used=recording();
    el.status.textContent=used?'记录中 · 已弹 '+state.take.keys.length+' 个音':'准备连弹';
    el.status.classList.toggle('on',used);
    el.sample.hidden=used || !state.builtin || el.scope.value!=='all';
    el.discard.hidden=!used;
    el.find.disabled=!used;
    el.timing.disabled=el.bpm.disabled=used;
    el.info.textContent=state.take.stack?'请在模拟琴键上补一个音，加入上一组和弦。':
      (used?'继续弹奏，弹完后点「结束并对比」。':'从第一个音开始记录，弹奏中不提示对错。')+
      (timing()?'按 '+bpm()+' BPM 检查起音，容差 ±120 毫秒。':'按自己的速度弹即可。');
  }
  function lockTakeControls() {
    const locked=recording();
    el.openScore.disabled=el.openTake.disabled=el.example.disabled=el.version.disabled=locked;
    el.exportCard.disabled=el.scope.disabled=el.step.disabled=el.play.disabled=locked;
  }
  function renderPage() {
    const count=state.selection.pages.length;
    el.prev.disabled=state.page===0;
    el.next.disabled=state.page>=count-1;
    el.page.textContent='原谱 '+(state.page+1)+' / '+count;
    draw.practice(state.selection,state.page);
  }

  function describe(issue) {
    const event=issue.row.anchor;
    if (issue.type==='miss') return '漏弹 '+spell(event,issue.want);
    if (issue.type==='extra') return '多弹 '+name(issue.got);
    if (issue.type==='wrong') return '应弹 '+spell(event,issue.want)+'　实弹 '+name(issue.got);
    return (issue.shift<0?'提前 ':'晚了 ')+Math.abs(issue.shift)+' 毫秒';
  }
  function renderReview() {
    const {result,selected,source,bars}=state.review;
    const {issues,rows}=result,issue=issues[selected];
    const totals=Object.entries(kinds).map(([type,label])=>{
      const n=issues.filter(i=>i.type===type).length;
      return n?label+' '+n:'';
    }).filter(Boolean);
    el.reviewTitle.textContent=source+'复盘';
    el.summary.textContent=issue?totals.join(' · '):
      (result.rhythm?'音高与起音均在容差内':'本次核对了音高、八度和顺序。');
    el.locations.hidden=!issue;
    if (issue) el.locations.value=issue.row.anchor.bar;
    el.seek.hidden=!issue;
    el.index.textContent=(selected+1)+' / '+issues.length;
    el.back.disabled=selected===0;
    el.forward.disabled=selected+1>=issues.length;
    el.drill.hidden=!issue;el.retry.hidden=!!issue;
    el.kind.classList.toggle('bad',!!issue);
    el.kind.textContent=issue?kinds[issue.type]:'全部弹对';
    if (!issue) {
      el.where.textContent=el.scope.selectedOptions[0].textContent;
      el.diff.textContent=rows.length+' 组音符全部吻合';
      renderPage();
      return;
    }
    const {anchor,a,before}=issue.row;
    const den=state.score.lines[anchor.line].den;
    el.where.textContent=locationOf(anchor)+(!a?(before?'前':'后'):'')+
      (den===4?'':'（'+den+' 分音符为一拍）');
    el.diff.textContent=describe(issue);
    draw.review(state.score,result,issue,el.where.textContent+'，'+el.diff.textContent);
  }
  function render() {
    const review=state.mode==='review',done=finished();
    el.study.hidden=done||review;
    el.complete.hidden=!done;
    el.review.hidden=!review;
    el.deck.hidden=done||review;
    el.exit.hidden=!review;
    el.pickScope.hidden=review||state.drill;
    el.returnReview.hidden=!state.drill;
    lockTakeControls();
    el.step.setAttribute('aria-pressed',String(stepping()));
    el.flow.setAttribute('aria-pressed',String(!stepping()));
    el.pages.hidden=state.mode!=='flow'||state.selection.pages.length===1;
    el.paperCaption.hidden=!el.pages.hidden;
    el.paperCaption.textContent=review&&state.review.result.issues.length?'上行原谱 · 下行实弹':'墨水屏预览 · 200 × 200';
    if (review) {renderReview();return;}
    if (done) {
      const {errors,index}=state.guide;
      el.doneTitle.textContent=state.drill?state.review.bars.length+' 个小节重练完成':'已弹完 '+index+' 组音符';
      el.doneInfo.textContent=(errors?'已纠正 '+errors+' 次错音。':'所有音一次弹对。')+
        (state.drill?'可以回到原来的范围，连起来再试一次。':'试试连贯练习，弹完再看结果。');
      draw.practice(state.score,pageOf(state.events.at(-1)));
      return;
    }
    el.guide.hidden=!stepping();
    el.record.hidden=stepping();
    el.clear.hidden=!stepping();
    el.find.hidden=stepping();
    el.play.classList.toggle('primary',stepping());
    if (stepping()) renderGuide();
    else {renderRecord();renderPage();}
    keyboard();
  }
  function compare(played,source,whole=false) {
    audio.stop();clear();
    try {
      const events=whole?state.score.events:state.events;
      const result=align(events,played,{bpm:timing()?bpm():0});
      result.rhythm=timing();
      if (whole) {
        el.scope.value='all';
        state.selection=state.score;
      }
      state.review={result,selected:0,source,bars:problemBars(result)};
      const byBar=new Map();
      result.issues.forEach((item,i)=>{
        const {bar}=item.row.anchor;
        if (!byBar.has(bar)) byBar.set(bar,{first:i,label:barName(item.row.anchor),count:0});
        byBar.get(bar).count++;
      });
      el.locations.replaceChildren();
      for (const [bar,{label,count,first}] of byBar) {
        const option=new Option(label+' · '+count+' 处',bar);
        option.dataset.first=first;
        el.locations.append(option);
      }
      state.page=0;
      state.drill=false;
      state.mode='review';
      render();
    } catch (e) {fail(e.message);}
  }
  function sample() {
    const arr=state.events.map(e=>({notes:e.notes.slice(),ms:(e.time-state.events[0].time)*beatMs()}));
    if (state.score.grand) {
      arr[0].notes.shift();arr[2].notes[0]+=2;
    } else {
      arr[2].notes[0]+=1;
      arr.splice(5,1);
      arr.splice(6,0,{notes:[62],ms:6.5*beatMs()});
    }
    if (timing()) arr[1].ms+=175;
    compare(arr,'示例');
  }
  function input(n,ms,simulated=false) {
    if (simulated) midiMonitor?.pushSimulated(n,ms);
    if (state.mode==='review'||finished()||n<21||n>108) return;
    clear();
    pomodoro?.activity();
    if (simulated) audio.play([[[n],0]]);
    else audio.stop();
    if (stepping()) {
      state.guide.press(n,ms);
      ensureVisible();
      render();
    } else {
      const first=!recording();
      state.take.press(n,ms,simulated);
      // No automatic finish based on elapsed time or key count. Even a long
      // pause, omission or extra note is part of this take. Keep the paper still.
      if (first) {
        lockTakeControls();
        el.undo.disabled=el.chord.disabled=false;
      }
      el.chord.setAttribute('aria-pressed','false');
      renderRecord();
    }
  }

  function sound(e,ms) {
    // One physical key can be written in several voices. Keep the longest
    // sounding value and include any tied continuation in the preview.
    return [e.notes,ms,e.notes.map(n=>e.grace?Math.min(70,beatMs()/8):
      beatMs()*Math.max(...e.pitches.filter(p=>p.n===n).map(p=>p.sustain)))];
  }
  function playScore() {
    let time=0;
    const events=state.events.map((e,i,all)=>{
      if (i) {
        const prev=all[i-1];
        time+=state.drill&&e.bar>prev.bar+1?2:e.time-prev.time;
      }
      return sound(e,time*beatMs());
    });
    audio.play(events,el.play);
  }
  function listen() {
    const {result,selected}=state.review;
    const focus=result.issues[selected]?.index??0;
    const clip=result.rows.slice(Math.max(0,focus-2),focus+3);
    const src=clip.filter(r=>r.a),got=clip.filter(r=>r.b);
    const original=src.map(r=>sound(r.a,(r.a.time-src[0].a.time)*beatMs()));
    // Leave a pause before the performance, even if the excerpt starts
    // with a bass note tied across several measures.
    const offset=(original.at(-1)?.[1]||0)+1250;
    for(const [,ms,lengths] of original)for(let i=0;i<lengths.length;i++)
      lengths[i]=Math.min(lengths[i],offset-ms-500);
    const both=original.concat(got.map(r=>[r.b.notes,offset+Math.min(9000,r.b.ms-got[0].b.ms)]));
    audio.play(both,el.hear);
  }
  function seek(d) {
    audio.stop();
    state.review.selected+=d;
    renderReview();
  }
  el.step.onclick=()=>{if (!stepping()) start('step');};
  el.unfold.onclick=()=>{
    const unfolded=el.unfold.getAttribute('aria-pressed')!=='true';
    el.unfold.setAttribute('aria-pressed',String(unfolded));
    el.unfold.textContent=unfolded?'恢复八度线':'展开八度线';
    draw.setUnfolded(unfolded);
    render();
  };
  el.flow.onclick=()=>{if (stepping()) start('flow');};
  el.scope.onchange=()=>start(state.mode);
  el.version.onchange=()=>loadScore(demo(el.version.value==='grand'),true);
  el.example.onclick=()=>loadScore(demo(),true);
  el.timing.onchange=renderRecord;
  el.bpm.onchange=()=>{
    el.bpm.value=bpm();
    if(!recording())state.take.windowMs=chordWindow(state.events,bpm());
    renderRecord();
  };
  el.prev.onclick=()=>{state.page--;renderPage();};
  el.next.onclick=()=>{state.page++;renderPage();};
  el.clear.onclick=el.repeat.onclick=()=>start('step',state.drill);
  el.continue.onclick=el.retry.onclick=el.exit.onclick=el.discard.onclick=()=>start('flow');
  el.find.onclick=()=>compare(state.take.played,'连弹');
  el.sample.onclick=sample;
  el.drill.onclick=()=>start('step',true);
  el.returnReview.onclick=()=>{
    audio.stop();clear();
    state.mode='review';state.drill=false;
    render();
  };
  el.back.onclick=()=>seek(-1);el.forward.onclick=()=>seek(1);
  el.locations.onchange=()=>seek(Number(el.locations.selectedOptions[0].dataset.first)-state.review.selected);
  el.play.onclick=playScore;
  el.hearTarget.onclick=()=>audio.play([[state.guide.pending,0]]);
  el.hear.onclick=listen;
  el.keyboard.onclick=()=>{state.deck=!state.deck;keyboard();};
  el.lower.onclick=()=>{state.octave--;keyboard();};
  el.higher.onclick=()=>{state.octave++;keyboard();};
  el.highlight.onchange=()=>{ensureVisible();keyboard();};
  el.chord.onclick=()=>{state.take.stack=!state.take.stack;keyboard();renderRecord();};
  el.undo.onclick=()=>{
    audio.stop();clear();
    if (stepping()) state.guide.undo();
    else state.take.undo();
    ensureVisible();render();
  };
  narrow.addEventListener('change',()=>{ensureVisible();keyboard();});
  el.openScore.onclick=()=>el.scoreFile.click();
  el.openTake.onclick=()=>el.takeFile.click();
  el.exportCard.onclick=()=>{
    clear();
    try {
      const blob=new Blob([exportCard(state.score)],{type:'application/json'});
      const link=document.createElement('a');
      link.download=cardFilename(state.score);
      const url=URL.createObjectURL(blob);
      link.href=url;
      setTimeout(()=>URL.revokeObjectURL(url),60000);
      link.click();
      el.exportInfo.textContent='请将下载的全曲文件「'+link.download+'」复制到 SD 卡根目录下的 scores 文件夹。';
      el.exportInfo.hidden=false;
    } catch(e) {fail(e.message||'导出曲谱失败。');}
  };
  async function read(inputFile,isScore) {
    const file=inputFile.files[0];inputFile.value='';
    if (!file) return;
    const id=++loadId;clear();
    try {
      if (file.size>8e6) throw Error('请选择小于 8 MB 的乐谱或演奏文件。');
      const data=new Uint8Array(await file.arrayBuffer());
      const value=isScore?await readFile(data,file.name.replace(/[.][^.]*$/,'')):readMidi(data,state.score.events);
      if (id!==loadId || recording()) return;
      if (isScore) loadScore(value,false);
      else compare(value,'MIDI 演奏',true);
    } catch (e) {if (id===loadId) fail(e.message||'读取失败，请检查文件格式。');}
  }
  el.scoreFile.onchange=()=>read(el.scoreFile,true);
  el.takeFile.onchange=()=>read(el.takeFile,false);
  if (globalThis.attachKeyboard) {
    globalThis.attachKeyboard(
      el,
      input,
      fail,
      clear,
      midiMonitor?(data,ts,src)=>midiMonitor.pushRaw(data,ts,src):null,
      midiMonitor?name=>midiMonitor.setPort(name):null
    );
  }
  loadScore(demo(),true);
})();
