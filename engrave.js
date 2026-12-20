(function(root){
  'use strict';
  // Coordinates match a 200 x 200, single-bit panel. No browser font for music glyphs.
  function engraver(canvas) {
    const b=document.createElement('canvas');b.width=200;b.height=200;
    const g=b.getContext('2d',{willReadFrequently:true}), out=canvas.getContext('2d');
    const {pitchOf}=root.InkScore;
    const middle=sign=>sign==='G'?34:22;
    const yFor=(mid,sign,step)=>Math.round(mid+(middle(sign)-step)*4);
    function text(t,x,y,size=12,face='Arial, sans-serif',weight=600,align='left'){
      g.textAlign=align;g.font=weight+' '+size+'px '+face;g.textBaseline='middle';g.fillText(t,x,y);
    }
    function line(x,y,x2,y2,w=1.3){
      g.beginPath();g.lineWidth=w;g.moveTo(x,y);g.lineTo(x2,y2);g.stroke();
    }
    function dot(x,y,r=1.4){
      g.beginPath();g.arc(x,y,r,0,Math.PI*2);g.fill();
    }
      function clef(x,y,scale) {
        g.save();g.translate(x,y);g.scale(scale,scale);
        g.lineCap="round";g.lineJoin="round";
        g.beginPath();g.moveTo(2,5);
        g.bezierCurveTo(-5,3,-4,-5,2,-6);
        g.bezierCurveTo(13,-8,14,8,3,9);
        g.bezierCurveTo(-5,10,-10,5,-10,-2);
        g.bezierCurveTo(-10,-13,6,-17,3,-28);
        g.bezierCurveTo(1,-35,-5,-24,-3,-16);
        g.lineTo(4,13);g.bezierCurveTo(6,22,-5,23,-5,16);
        g.lineWidth=1.55;g.stroke();
        g.beginPath();g.arc(-3.5,16.5,2.7,0,Math.PI*2);g.fill();
        g.beginPath();g.moveTo(-9,2);g.bezierCurveTo(-11,-12,8,-13,4,-27);
        g.bezierCurveTo(2,-17,-13,-16,-9,2);g.fill();
        g.beginPath();g.moveTo(-2,2);g.bezierCurveTo(-2,-4,7,-6,10,1);
        g.bezierCurveTo(10,-9,-4,-9,-2,2);g.fill();g.restore();
      }
    function bass(x,y){
      g.beginPath();g.moveTo(x-7,y-6);
      g.bezierCurveTo(x-6,y-21,x+12,y-19,x+6,y-4);
      g.bezierCurveTo(x+4,y+3,x-3,y+8,x-9,y+11);
      g.bezierCurveTo(x+7,y-1,x+6,y-17,x-1,y-15);
      g.bezierCurveTo(x-4,y-14,x-6,y-11,x-7,y-6);g.fill();
      dot(x-4,y-7,3.1);dot(x+10,y-12,1.5);dot(x+10,y-4,1.5);
    }
    function staff(mid,sign,meter,ending){
      for(let n=-2;n<=2;n++)g.fillRect(6,mid+n*8,188,1);
      g.fillRect(6,mid-16,1,33);g.fillRect(193,mid-16,1,33);
      if(ending){g.fillRect(188,mid-16,1,33);g.fillRect(192,mid-16,3,33);}
      if(sign==='G')clef(20,mid+8,1.08);else bass(19,mid);
      if(meter){
        text(meter.num,42,mid-7,18,'Georgia,serif',700,'center');
        text(meter.den,42,mid+9,18,'Georgia,serif',700,'center');
      }
    }
    function accidental(x,y,v){
      if(v===1) {
        line(x-2,y-6,x-2,y+7);line(x+2,y-7,x+2,y+6);
        line(x-4,y-1,x+4,y-3,1.8);line(x-4,y+3,x+4,y+1,1.8);
      } else if(v===-1) {
        line(x-2,y-10,x-2,y+5);
        g.beginPath();g.moveTo(x-2,y+5);g.bezierCurveTo(x+7,y+1,x+3,y-6,x-2,y-1);g.lineWidth=1.7;g.stroke();
      } else {
        line(x-2,y-7,x-2,y+4);line(x+2,y-4,x+2,y+7);
        line(x-2,y-2,x+2,y-4,1.9);line(x-2,y+4,x+2,y+2,1.9);
      }
    }
    function head(x,y,hollow) {
      g.beginPath();g.ellipse(x,y,5.25,3.65,-.3,0,Math.PI*2);g.fill();
      if(hollow){g.save();g.fillStyle='white';g.beginPath();g.ellipse(x,y,3.6,1.9,-.3,0,Math.PI*2);g.fill();g.restore();}
    }
    function mark(x,y,dashed=false){
      g.save();g.beginPath();g.arc(x,y,9,0,Math.PI*2);g.lineWidth=1.65;
      if(dashed)g.setLineDash([2.6,3]);g.stroke();g.restore();
    }
    function rest(x,y,d,full) {
      if(full||d>=2)g.fillRect(x-5,y-(full||d>=4?8:4),10,4);
      else if(d>=1){
        g.beginPath();g.moveTo(x-3,y-10);g.lineTo(x+2,y-4);g.lineTo(x-2,y+1);g.lineTo(x+3,y+6);
        g.bezierCurveTo(x-4,y+2,x-5,y+5,x-1,y+10);g.lineWidth=2.4;g.stroke();
      } else {
        dot(x-3,y-4,2);line(x-3,y-3,x+4,y-6);line(x+4,y-6,x-1,y+8,1.9);
        if(d<.5){dot(x-5,y+1,2);line(x-5,y+2,x+2,y-1);}
      }
      if(!full && [3,1.5,.75,.375].includes(d))dot(x+8,y-3);
    }
    function group(x,mid,sign,item,focus,plain=false){
      if(item?.rest){rest(x,mid,item.d,item.fullRest);return;}
      if(!item?.pitches?.length)return;
      const pitches=item.pitches.slice().sort((a,b)=>a.step-b.step);
      const bottom=yFor(mid,sign,pitches[0].step),top=yFor(mid,sign,pitches.at(-1).step);
      const down=(top+bottom)/2<=mid;
      if(down)pitches.reverse();
      let previous=-999, flip=false,marked=null;
      const d=item.d||1;
      for(const p of pitches){
        const y=yFor(mid,sign,p.step);
        const adj=Math.abs(p.step-previous)===1;
        flip=adj&&!flip;previous=p.step;
        const cx=flip?x+(down?-8:8):x;
        for(let k=24;k<=Math.abs(y-mid);k+=8)g.fillRect(cx-8,mid+Math.sign(y-mid)*k,17,1);
        if(p.alter || p.natural)accidental(Math.min(x,cx)-10,y,p.alter);
        head(cx,y,!plain && d>=2);
        if(!plain && [3,1.5,.75,.375].includes(d))dot(cx+9,y-((y-mid)%8===0?4:0));
        if(p.n===focus)marked={x:cx,y};
      }
      if(!plain && d<4){
        const sx=x+(down?-4:4), a=down?top:bottom, end=down?bottom+22:top-22;
        line(sx,a,sx,end,1.5);
        const dir=down?-1:1;
        for(let i=0;i<(d<.5?2:d<1?1:0);i++){
          const t=end+dir*i*5;
          g.beginPath();g.moveTo(sx,t);g.bezierCurveTo(sx+2,t+dir*6,sx+10,t+dir*6,sx+6,t+dir*14);
          g.quadraticCurveTo(sx+8,t+dir*8,sx,t+dir*5);g.fill();
        }
      }
      if(marked)mark(marked.x,marked.y);
    }
    function label(t,y){text(t,8,y,12,'"Noto Sans CJK SC","PingFang SC","Microsoft YaHei",sans-serif',600);}
    function paintBase() {
      g.fillStyle='white';g.fillRect(0,0,200,200);g.fillStyle='black';g.strokeStyle='black';
      g.lineJoin='round';g.lineCap='round';
    }
    function finish(alt){
      const image=g.getImageData(0,0,200,200), px=image.data;
      for(let i=0;i<px.length;i+=4){
        const w=px[i]>=150;
        px[i]=w?231:25;px[i+1]=w?232:28;px[i+2]=w?219:25;
      }
      out.putImageData(image,0,0);
      canvas.setAttribute('aria-label',alt);
    }
    function practice(score,page) {
      paintBase();
      const p=score.pages[page],rows=p.lines.flatMap(l=>l.parts.map(part=>({l,part})));
      const offset=rows.length===1?47:0;
      rows.forEach(({l,part},j)=>{
        const mid=53+95*j+offset;
        const meter=l.first && (!j || l.num!==rows[0].l.num || l.den!==rows[0].l.den || score.grand);
        if(!score.grand||!j)text(l.label+(l.first?'':'…'),9,mid-39,12);
        staff(mid,part.sign,meter?l:null,l.index===score.lines.length-1);
        const min=meter?67:53, span=173-min;
        const positions=l.columns;
        for(const item of part.items){
          const col=positions.indexOf(item.at);
          const left=positions.length===1?115:min;
          const x=Math.round(left+span*col/Math.max(1,positions.length-1));
          group(x,mid,part.sign,item);
        }
        if(!part.items.length)rest(115,mid,4,true);
      });
      if(score.grand && rows.length===2)g.fillRect(6,69,1,64);
      finish('原谱，第 '+p.lines.map(l=>l.label).join('、')+' 小节。'+p.events.map(e=>e.notes.map(root.InkCompare.name).join('+')).join(' '));
    }
    // Compare on a shared pitch scale, including the ledger lines of distant
    // mistakes. Only the current attack group is shown, so no duration is implied.
    function guideComparison(parts,{current,matched,pending,mistakes}) {
      const {written}=root.InkScore;
      const target=current.pitches;
      const waiting=target.filter(p=>pending.includes(p.n));
      const played=target.filter(p=>matched.includes(p.n));
      for(const n of mistakes) {
        const near=waiting.reduce((a,b)=>Math.abs(a.n-n)<=Math.abs(b.n-n)?a:b);
        const byPitch=parts.findIndex(p=>p.sign===(n>=60?'G':'F'));
        const staff=Math.abs(near.n-n)<=12 || byPitch<0 ? near.staff : byPitch;
        played.push({...pitchOf(n,near.alter<0),staff});
      }
      function column(pitches,sign) {
        const notes=[];
        for(const p of pitches.sort((a,b)=>a.step-b.step)){
          const y=yFor(0,sign,p.step),acc=p.alter||p.natural;
          let x=0;
          for(const q of notes) {
            const dy=Math.abs(y-q.y);
            if(dy<8 || (acc && dy<14)) x=Math.max(x,q.x+(acc?23:12));
          }
          notes.push({p,x,y,acc});
        }
        const width=Math.max(0,...notes.map(n=>n.x));
        return {notes,width};
      }
      const rows=parts.map(({sign},i)=>{
        const cols=[target,played].map(list=>column(list.filter(p=>p.staff===i),sign));
        const ys=cols.flatMap(c=>c.notes.map(p=>p.y));
        const above=Math.max(28,...ys.map(y=>12-y)),below=Math.max(28,...ys.map(y=>12+y));
        return {sign,cols,above,below};
      });
      const height=rows.reduce((h,r)=>h+r.above+r.below,0)+12*(rows.length-1);
      const scale=Math.min(rows.length===1?1.75:1.33,162/height);
      const divider=112;
      for(let y=7;y<166;y+=7)g.fillRect(divider,y,1,4);
      let top=(172-height*scale)/2;
      for(const {sign,cols,above,below} of rows) {
        const mid=Math.round(top+above*scale);
        top+=(above+below+12)*scale;
        for(let n=-2;n<=2;n++)g.fillRect(6,Math.round(mid+n*8*scale),188,1);
        for(const x of [6,193])g.fillRect(x,Math.round(mid-16*scale),1,Math.round(32*scale)+1);
        g.save();g.translate(7,mid);g.scale(scale,scale);
        if(sign==='G')clef(14,8,1.07);else bass(13,0);
        g.restore();
        cols.forEach(({notes,width},side)=>{
          const start=side?divider+2:9+26*scale,end=side?192:divider-2;
          const size=Math.min(scale,(end-start)/(width+32));
          const origin=(start+end-(width-8)*size)/2;
          for(const {x,y} of notes){
            for(let k=24;k<=Math.abs(y);k+=8) {
              g.fillRect(Math.round(origin+(x-8)*size),Math.round(mid+Math.sign(y)*k*scale),Math.round(16*size)+1,1);
            }
          }
          for(const {p,x,y,acc} of notes){
            const hollow=matched.includes(p.n);
            const ring=side && !hollow && !notes.some(q=>q.p!==p && Math.hypot(q.x-x,q.y-y)<20);
            g.save();g.translate(origin+x*size,mid+y*scale);g.scale(size,size);
            if(ring)mark(0,0);
            head(0,0,hollow);
            if(acc)accidental(ring?-15:-11,0,p.alter);
            g.restore();
          }
        });
      }
      g.fillRect(6,173,188,1);g.fillRect(divider,173,82,27);
      text('应弹',60,187,15,'sans-serif',700,'center');
      g.fillStyle='white';text('实弹',153,187,15,'sans-serif',700,'center');
      const names=notes=>[...new Set(notes.slice().sort((a,b)=>a.n-b.n).map(written))].join('、');
      finish('第 '+current.label+' 小节，第 '+current.beat+' 拍。左边应弹 '+names(target)+
        '，右边实弹 '+names(played)+'，错音 '+names(played.filter(p=>!matched.includes(p.n)))+
        '，还差 '+names(waiting));
    }
    function guide(score,session) {
      const {current,matched,mistakes}=session;
      const {parts}=score.lines[current.line];
      paintBase();
      if(mistakes.length) return guideComparison(parts,session);
      parts.forEach((part,staffIndex)=>{
        const sign=part.sign, mid=parts.length===1 ? 100 : 50+100*staffIndex;
        const item=part.items.find(i=>i.at===current.at);
        const pitches=item?.pitches||[];
        const height=Math.max(34,...pitches.map(p=>4*Math.abs(p.step-middle(sign))+7));
        const scale=parts.length===1 ? 1.65 : Math.min(1.27,47/height);
        const space=8*scale;
        for(let n=-2;n<=2;n++)g.fillRect(7,Math.round(mid+n*space),186,1);
        g.fillRect(7,Math.round(mid-2*space),1,Math.round(4*space)+1);
        g.fillRect(192,Math.round(mid-2*space),1,Math.round(4*space)+1);
        g.save();
        g.translate(0,mid);g.scale(scale,scale);
        if(sign==='G')clef(7/scale+14,8,1.07);
        else bass(7/scale+13,0);
        group(100/scale,0,sign,item);
        if(pitches.length && pitches.every(p=>matched.includes(p.n))) {
          const x=159/scale;
          line(x-6,0,x-2,4,2.4);line(x-2,4,x+6,-6,2.4);
        }
        g.restore();
      });
      const notes=p=>current.pitches.filter(v=>p.includes(v.n)).map(root.InkScore.written).join('、');
      finish('第 '+current.label+' 小节，第 '+current.beat+' 拍。应弹 '+notes(current.notes)+
        (matched.length?'，已弹对 '+notes(matched):''));
    }
    function partOf(row,change) {
      const notes=row.anchor.pitches;
      return notes.find(p=>p.n===change.want)?.staff ?? (change.got!=null ? notes.slice().sort((a,b)=>Math.abs(a.n-change.got)-Math.abs(b.n-change.got))[0]?.staff : notes[0]?.staff) ?? 0;
    }
    function review(score,res,issue,desc) {
      paintBase();
      const target=issue.row, l=score.lines[target.anchor.line], hand=partOf(target,issue);
      const st=l.parts[hand],sign=st.sign;
      const sequence=res.rows.filter(r=>r.anchor.line===l.index);
      const selected=sequence.indexOf(target);
      const from=Math.max(0,Math.min(selected-2,sequence.length-5));
      const columns=sequence.slice(from,from+5);
      const t=53,u=150;
      label('原谱',14);label('实弹',111);
      text('第 '+l.label+' 小节',190,14,12,'"Noto Sans CJK SC",sans-serif',600,'right');
      const tag=({wrong:'错音',miss:'漏音',extra:'多音'})[issue.type] ||
        ((issue.shift>0?'+':'')+issue.shift+' ms');
      text(tag,190,111,12,'"Noto Sans CJK SC",sans-serif',600,'right');
      staff(t,sign,null,false);staff(u,sign,null,false);
      g.fillRect(7,98,186,1);
      for(const [j,r] of columns.entries()){
        const x=columns.length===1?114:Math.round(56+j*119/(columns.length-1));
        const highlight=r===target;
        const original=r.a?.pitches.filter(p=>p.staff===hand)||[];
        const item=r.a?st.items.find(g=>g.at===r.a.at):null;
        const played=[];
        let oct=0;
        for(const n of r.b?.notes||[]){
          const match=r.a?.pitches.find(p=>p.n===n);
          const change=r.edits.find(e=>e.got===n);
          if((match?.staff??partOf(r,change||{}))!==hand)continue;
          const p=match?{...match}:pitchOf(n,original.some(q=>q.alter<0));
          while(p.step-middle(sign)>11){p.step-=7;oct++;}
          while(p.step-middle(sign)<-11){p.step+=7;oct--;}
          played.push(p);
        }
        const timed=issue.shift!=null;
        if(item)group(x,t,sign,item,highlight?(timed?original[0]?.n:issue.want):null);
        group(x,u,sign,{pitches:played},highlight?(timed?played[0]?.n:issue.got):null,true);
        if(highlight && issue.type==='miss'){
          const step=original.find(p=>p.n===issue.want)?.step??middle(sign);
          mark(x,yFor(u,sign,step),true);
        }
        if(highlight && issue.type==='extra' && !item)mark(x,t,true);
        if(oct)text(oct>0?'8va':'8vb',x,112,10,'Arial,sans-serif',600,'center');
        if(highlight){
          g.beginPath();g.moveTo(x-4,93);g.lineTo(x+4,93);g.lineTo(x,98);g.closePath();g.fill();
        }
      }
      finish('上行是原谱，下行是实弹。'+desc);
    }
    return {guide,practice,review};
  }
  root.InkEngraver=engraver;
})(globalThis);
