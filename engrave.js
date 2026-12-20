(function(root){
  'use strict';
  // Coordinates match a 200 x 200, single-bit panel. No browser font for music glyphs.
  function engraver(canvas) {
    const b=document.createElement('canvas');b.width=200;b.height=200;
    const g=b.getContext('2d',{willReadFrequently:true}), out=canvas.getContext('2d');
    const {pitchOf,accidentalFor,barName,beatText,tupletLabel}=root.InkScore;
    let unfolded=false;
    const shiftOf=item=>unfolded?0:(item?.octaves||0);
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
    const keyWidth=fifths=>Math.abs(fifths||0)*9;
    function staff(mid,sign,meter,ending,scale=1,fifths=0){
      for(let n=-2;n<=2;n++)g.fillRect(6,Math.round(mid+n*8*scale),188,1);
      const y=Math.round(mid-16*scale),h=Math.round(32*scale)+1;
      for(const x of [6,193])g.fillRect(x,y,1,h);
      if(ending){g.fillRect(188,y,1,h);g.fillRect(192,y,3,h);}
      g.save();g.translate(7,mid);g.scale(scale,scale);
      if(sign==='G')clef(14,8,1.07);else bass(13,0);
      const keyPos=fifths<0 ? (sign==='G'?[4,1,5,2,6,3,7]:[6,3,7,4,8,5,2])
                            : (sign==='G'?[0,3,-1,2,5,1,4]:[2,5,1,4,7,3,6]);
      for(let i=0;i<Math.abs(fifths);i++)accidental(31+i*9,(keyPos[i]-4)*4,Math.sign(fifths));
      g.restore();
      if(meter){
        const mx=7+(35+keyWidth(fifths))*scale;
        text(meter.num,mx,mid-7*scale,18*scale,'Georgia,serif',700,'center');
        text(meter.den,mx,mid+9*scale,18*scale,'Georgia,serif',700,'center');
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
    const flags=item=>Math.max(0,Math.round(-Math.log2(item.base??item.d??1)));
    const stemLength=item=>22+5*Math.max(0,flags(item)-2);
    function dots(x,y,n){
      for(let i=0;i<n;i++)dot(x+9+i*5,y,1.55);
    }
    function rest(x,y,item) {
      const d=item.base??item.d,full=item.fullRest;
      if(item.type===null){
        g.save();g.fillStyle='white';g.fillRect(x-6,y-7,12,14);g.restore();
        text('休',x,y,11,'sans-serif',600,'center');
      } else if(!full && d>=8) {
        g.fillRect(x-2,y-8,4,d===8?8:16);
        if(d>=32)g.fillRect(x+4,y-8,4,16);
      } else if(full||d>=2)g.fillRect(x-5,y-(full||d>=4?8:4),10,4);
      else if(d>=1){
        g.beginPath();g.moveTo(x-3,y-10);g.lineTo(x+2,y-4);g.lineTo(x-2,y+1);g.lineTo(x+3,y+6);
        g.bezierCurveTo(x-4,y+2,x-5,y+5,x-1,y+10);g.lineWidth=2.4;g.stroke();
      } else {
        const n=flags(item),first=y-6-(n-1)*3;
        line(x+4,first,x-1-(n-1)*2,first+14+(n-1)*6,1.9);
        for(let i=0;i<n;i++){
          const a=x+4-i*2,b=first+i*6;
          dot(a-7,b+2,2.1);line(a-7,b+3,a,b,1.6);
        }
      }
      if(!full)dots(x,y-4,item.dots);
    }
    const stemDown=(item,center)=>item.stem==='down'||(item.stem!=='up' && center<=0);
    function group(x,mid,sign,item,focus,plain=false,fifths=0,inMeasure=false){
      if(item?.rest){rest(x,mid+(item.restY||0),item);return;}
      if(!item?.pitches?.length)return;
      const pitches=item.pitches.slice().sort((a,b)=>a.step-b.step);
      const bottom=yFor(mid,sign,pitches[0].step),top=yFor(mid,sign,pitches.at(-1).step);
      const down=stemDown(item,(top+bottom)/2-mid);
      if(down)pitches.reverse();
      let previous=-999, flip=false,marked=null;
      const d=item.base??item.d??1;
      for(const p of pitches){
        const y=yFor(mid,sign,p.step);
        const adj=Math.abs(p.step-previous)===1;
        flip=adj&&!flip;previous=p.step;
        const cx=flip?x+(down?-8:8):x;
        for(let k=24;k<=Math.abs(y-mid);k+=8)g.fillRect(cx-8,mid+Math.sign(y-mid)*k,17,1);
        const acc=accidentalFor(p,fifths,inMeasure);
        if(acc!==null)accidental(Math.min(x,cx)-10,y,acc);
        head(cx,y,!plain && d>=2);
        if(!plain && d>=8) {
          for(const side of [-1,1])line(cx+side*6,y-5,cx+side*6,y+5,1.6);
          if(d>=16)line(cx+6,y+4,cx+6,y+17,1.6);
          if(d>=32)line(cx-6,y+4,cx-6,y+17,1.6);
        }
        if(!plain && (p.held||p.tieStart)) {
          const side=down?-1:1;
          for(const dir of [-1,1]){
            if(dir<0?!p.held:!p.tieStart)continue;
            g.beginPath();g.moveTo(cx+dir*2,y+side*5);
            g.quadraticCurveTo(cx+dir*7,y+side*9,cx+dir*11,y+side*4);
            g.lineWidth=1.3;g.stroke();
          }
        }
        if(!plain)dots(cx,y-((y-mid)%8===0?4:0),item.dots);
        if(p.n===focus)marked={x:cx,y};
      }
      if(!plain && d<4 && item.stem!=='none'){
        const sx=x+(down?-4:4), a=down?top:bottom;
        const end=item.beamEnd??(down?bottom+stemLength(item):top-stemLength(item));
        line(sx,a,sx,end,1.5);
        const dir=down?-1:1;
        if(item.slash)line(sx-6,end+dir*11+4,sx+6,end+dir*11-4,1.6);
        for(let i=0;item.beamEnd==null && i<flags(item);i++){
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
    function shifted(item,octaves) {
      return item && octaves ? {...item,pitches:item.pitches.map(p=>({...p,step:p.step-7*octaves}))} : item;
    }
    // A column is a time, not a chord. Each voice keeps its own stem,
    // duration and rests. Construct display copies so that the guide can
    // omit tie continuations without changing the page or the next take.
    function writtenColumn(part,at,attacksOnly=false) {
      const list=part.items.filter(item=>item.at===at && !item.hidden);
      const source=list.find(item=>item.pitches.some(p=>!attacksOnly||!p.held));
      const octaves=shiftOf(source);
      const items=[];
      for(const item of list) {
        const pitches=attacksOnly?item.pitches.filter(p=>!p.held):item.pitches;
        if(attacksOnly && !pitches.length && (source || !item.rest))continue;
        const values=new Map();
        for(const p of pitches){
          const printed='writtenDuration' in p?p:item;
          const d=printed.type===null?null:printed.writtenDuration??item.d;
          if(!values.has(d))values.set(d,[]);
          values.get(d).push(p);
        }
        if(item.rest)values.set(item.writtenDuration??item.d,[]);
        for(const [d,heads] of values){
          const printed=heads[0] && 'base' in heads[0]?heads[0]:item;
          const base=printed.type===null?1:printed.base??d,dots=printed.dots??0;
          const g=shifted({...item,d,type:printed.type,base,dots,pitches:heads,stem:heads[0]?.stem||item.stem},octaves);
          if(printed.type===null && !item.rest)g.stem='none';
          if(part.voices?.length>1 && !g.stem)g.stem=part.voices.indexOf(g.voice)%2?'down':'up';
          items.push(g);
        }
      }
      if(part.voices?.length>1 || items.length>1) {
        const ys=items.flatMap(g=>g.pitches.map(p=>yFor(0,part.sign,p.step)));
        for(const item of items) {
          if(item.rest) {
            item.restY=item.stem==='down' ? Math.max(16,...ys.map(y=>y+16)) : Math.min(-16,...ys.map(y=>y-16));
          } else if(items.some(other=>other!==item && item.pitches.some(p=>other.pitches.some(q=>
            Math.abs(p.step-q.step)===1 || (p.step===q.step && (p.n!==q.n || (item.base>=2)!==(other.base>=2))))))){
            // Opposing stems can share a unison head, but seconds and
            // different head shapes need space on either side of the beat.
            item.dx=item.stem==='down'?-5:5;
          }
        }
      }
      return {items,octaves};
    }
    function drawVoices(items,sign,fifths,focus=null,inMeasure=false) {
      for(const item of items)group(item.dx||0,0,sign,item,focus,false,fifths,inMeasure);
    }
    function octaveLine(octaves,left,right,y) {
      if(!octaves)return;
      const above=octaves>0, number=Math.abs(octaves)===2?'15':'8';
      const suffix=(number==='8'?'v':'m')+(above?'a':'b');
      const a=Math.round(left),b=Math.round(right);
      const edge=Math.round(y)+(above?2:11),width=number==='8'?9:16;
      g.save();
      text(number,a,y+7,15,'Georgia,serif',700);
      const compact=b-a<width+22;
      if(!compact)text(suffix,a+width,y+(above?4:9),9,'Georgia,serif',700);
      for(let x=b;x>a+width+(compact?3:14);x-=8)g.fillRect(x-4,edge,5,1);
      g.fillRect(b,edge,1,above?7:-7);
      g.restore();
    }
    // Only connect beams actually specified in the file. A fragment that has
    // just one visible head (e.g. in the guide) keeps its individual flags.
    const beam=(item,number)=>item.beams?.find(b=>b.number===number)?.type;
    function prepareBeams(sign,columns) {
      const groups=[],open=new Map();
      for(const {x,items} of columns)for(const item of items) {
        const {voice,stem,pitches}=item,primary=beam(item,1);
        if(!primary || !flags(item) || !pitches.length || stem==='none'){
          open.delete(voice);continue;
        }
        if(primary==='begin'||!open.has(voice)){
          const group=[];groups.push(group);open.set(voice,group);
        }
        const ys=pitches.map(p=>yFor(0,sign,p.step));
        open.get(voice).push({x,item,top:Math.min(...ys),bottom:Math.max(...ys)});
        if(primary==='end')open.delete(voice);
      }
      return groups.filter(group=>{
        if(group.length<2)return false;
        const stems=new Set(group.map(v=>v.item.stem).filter(Boolean));
        if(stems.size>1)return false;
        const down=stems.size?stems.has('down'):group.reduce((y,p)=>y+p.top+p.bottom,0)<=0;
        const edge=p=>down?p.bottom:p.top;
        const incline=Math.max(-6,Math.min(6,(edge(group.at(-1))-edge(group[0]))/2));
        const slope=p=>incline*(p.x-group[0].x)/(group.at(-1).x-group[0].x||1);
        const targets=group.map(p=>edge(p)+(down?1:-1)*stemLength(p.item)-slope(p));
        const end=down?Math.max(...targets):Math.min(...targets);
        for(const p of group){
          p.item.stem=down?'down':'up';
          p.item.beamEnd=end+slope(p);
          p.item.beamGroup=group;
        }
        return true;
      });
    }
    function drawBeams(groups,row) {
      // A fractional-width canvas stroke can cover four rows after the
      // one-bit threshold. If a staff line fills the last gap, two beams
      // become a single bar. Use integral strips and leave two clear rows.
      const spacing=Math.max(3,Math.round(5*row.scale)),thickness=spacing-2;
      function band(x1,y1,x2,y2) {
        const a=Math.round(x1),b=Math.round(x2);
        for(let x=Math.min(a,b);x<=Math.max(a,b);x++){
          const y=y1+(y2-y1)*(x-a)/(b-a||1);
          g.fillRect(x,Math.round(y-thickness/2),1,thickness);
        }
      }
      for(const group of groups) {
        const dir=group[0].item.stem==='down'?-1:1;
        const x=p=>p.x+((p.item.dx||0)+4*dir)*row.scale;
        const y=(p,level)=>row.mid+p.item.beamEnd*row.scale+dir*(level-1)*spacing;
        for(const [i,p] of group.entries())for(let level=1;level<=flags(p.item);level++){
          const type=beam(p.item,level),next=group[i+1];
          if(next && (type==='begin'||type==='continue') &&
             ['continue','end'].includes(beam(next.item,level))) {
            band(x(p),y(p,level),x(next),y(next,level));
          } else if(level>1 && (type==='forward hook'||type==='backward hook'||
                    (!next && type==='begin')||(!i && type==='end')||!type)) {
            const side=next && (type==='forward hook'||!i)?1:-1;
            band(x(p),y(p,level),x(p)+side*7*row.scale,y(p,level));
          }
        }
      }
    }
    // Retain placement, label visibility and explicit brackets, including
    // independent tuplets with the same MusicXML number in separate voices.
    function tupletRows(columns,top,bottom,paint,staffHeight) {
      const spans=new Map(),rows={above:[],below:[]};
      for(const {x,items} of columns)for(const item of items)for(const t of item.tuplets||[]){
        if(!spans.has(t.id))spans.set(t.id,{...t,start:x,first:item,beamed:!!item.beamGroup});
        const span=spans.get(t.id);
        span.end=x;
        span.beamed &&= item.beamGroup===span.first.beamGroup;
      }
      // Shorter inner brackets sit nearer the staff.
      const sorted=[...spans.values()].sort((a,b)=>(a.end-a.start)-(b.end-b.start));
      for(const s of sorted) {
        const {start,end,first,show}=s;
        const bracket=end>start && (s.bracket==='yes'||(!s.bracket && !s.beamed));
        if(!bracket && show==='none')continue;
        const label=show==='none'?'':show==='both'?s.actual+':'+s.normal:String(s.actual);
        const center=(start+end)/2,half=label.length*3.6+3;
        const above=s.placement?s.placement==='above':first.stem!=='down';
        const lanes=above?rows.above:rows.below;
        const left=Math.min(start-5,center-half),right=Math.max(end+5,center+half);
        let layer=lanes.findIndex(l=>l.every(p=>right<p.left||p.right<left));
        if(layer<0){layer=lanes.length;lanes.push([]);}
        lanes[layer].push({left,right,center,label,half,bracket});
      }
      const total=rows.above.length+rows.below.length;
      const height=Math.min(14,(bottom-top)*.45/Math.max(1,total));
      const inset=Math.max(0,(bottom-top-height*total-staffHeight)/2);
      if(paint)for(const [placement,lanes] of Object.entries(rows)){
        const dir=placement==='above'?1:-1;
        for(const [i,lane] of lanes.entries()){
          const y=(dir>0?top:bottom)+dir*(inset+(lanes.length-i-.5)*height);
          for(const {left,right,center,label,half,bracket} of lane){
            if(label)text(label,center,y+1,Math.min(14,height+1),'Georgia,serif','italic 700','center');
            if(!bracket)continue;
            for(const [a,b] of [[left,center-half],[right,center+half]]){
              line(a,y,a,y+dir*4);
              if(!label)line(a,y,center,y);
              else if(Math.abs(a-b)>1)line(a,y,b,y);
            }
          }
        }
      }
      return [top+height*rows.above.length,bottom-height*rows.below.length];
    }
    // Each row may cover several consecutive columns under one dashed line.
    // Reserve the symbol's height in screen pixels before fitting the staff.
    function fitRow(sign,columns,top,bottom,cap=1,printTuplets=true) {
      let above=28,below=29;
      const runs=[];
      let run;
      for(const {x,octaves,items} of columns){
        if(octaves) {
          if(run?.octaves===octaves)run.end=x;
          else {run={octaves,start:x,end:x};runs.push(run);}
        } else run=null;
        for(const item of items){
          if(item?.rest) {
            const radius=12+3*Math.max(0,flags(item)-1);
            above=Math.max(above,radius-(item.restY||0));
            below=Math.max(below,radius+(item.restY||0));
          }
          if(!item?.pitches?.length)continue;
          const ys=item.pitches.map(p=>yFor(0,sign,p.step));
          const a=Math.min(...ys),b=Math.max(...ys);
          above=Math.max(above,12-a);below=Math.max(below,b+12);
          if(item.base<4 && item.stem!=='none'){
            if(stemDown(item,a+b))below=Math.max(below,2+(item.beamEnd??b+stemLength(item)));
            else above=Math.max(above,2-(item.beamEnd??a-stemLength(item)));
          }
          if(item.base>=16)below=Math.max(below,b+19);
        }
      }
      for(const {octaves,start,end} of runs) {
        octaveLine(octaves,Math.max(26,start-29),Math.min(190,end+13),octaves>0?top:bottom-14);
      }
      if(runs.some(r=>r.octaves>0))top+=16;
      if(runs.some(r=>r.octaves<0))bottom-=16;
      [top,bottom]=tupletRows(columns,top,bottom,printTuplets,(above+below)*cap);
      const scale=Math.min(cap,(bottom-top-1)/(above+below));
      const mid=Math.round((top+bottom+(above-below)*scale)/2);
      return {mid,scale};
    }
    function drawColumn(x,row,draw) {
      g.save();g.translate(x,row.mid);g.scale(row.scale,row.scale);
      draw();g.restore();
    }
    function practice(score,page) {
      paintBase();
      const p=score.pages[page],rows=p.lines.flatMap(l=>l.parts.map(part=>({l,part})));
      const positions=[];
      rows.forEach(({l,part},j)=>{
        const meter=l.first && (!j || l.num!==rows[0].l.num || l.den!==rows[0].l.den || score.grand);
        const width=Math.max(...l.parts.map(p=>keyWidth(p.fifths)));
        const cap=Math.min(1,60/(43+width));
        const min=Math.round(10+((meter?57:43)+width)*cap),span=176-min-l.padding.reduce((a,b)=>a+b,0);
        let extra=0;
        const columns=l.columns.map((at,col)=>{
          const x=l.columns.length===1?115:Math.round(min+extra+span*col/(l.columns.length-1));
          extra+=l.padding[col];
          return {x,...writtenColumn(part,at)};
        }).filter(col=>col.items.length);
        const top=rows.length===1?28:100*j+4,bottom=rows.length===1?172:100*j+96;
        const beams=prepareBeams(part.sign,columns);
        const row=fitRow(part.sign,columns,top,bottom,cap);
        positions.push(row);
        if(!score.grand||!j)text((l.pickup?'弱起':l.label)+(l.first?'':'…'),9,top+9,12);
        staff(row.mid,part.sign,meter?l:null,l.index===score.lines.length-1,row.scale,part.fifths);
        for(const {x,items} of columns)drawColumn(x,row,()=>drawVoices(items,part.sign,part.fifths,null,true));
        drawBeams(beams,row);
      });
      if(score.grand && rows.length===2)g.fillRect(6,positions[0].mid,1,positions[1].mid-positions[0].mid);
      finish('原谱，'+p.lines.map(barName).join('、')+'。'+p.events.map(e=>e.notes.map(root.InkCompare.name).join('+')).join(' '));
    }
    // Compare on a shared pitch scale, including the ledger lines of distant
    // mistakes. Only the current attack group is shown, so no duration is implied.
    function guideComparison(parts,{current,matched,pending,mistakes}) {
      const {written}=root.InkScore;
      const target=current.pitches.filter((p,i,all)=>i===all.findIndex(q=>q.n===p.n && q.staff===p.staff));
      const waiting=target.filter(p=>pending.includes(p.n));
      const played=target.filter(p=>matched.includes(p.n));
      for(const n of mistakes) {
        const near=waiting.reduce((a,b)=>Math.abs(a.n-n)<=Math.abs(b.n-n)?a:b);
        const byPitch=parts.findIndex(p=>p.sign===(n>=60?'G':'F'));
        const staff=Math.abs(near.n-n)<=12 || byPitch<0 ? near.staff : byPitch;
        played.push({...pitchOf(n,parts[staff].fifths<0 || near.alter<0),staff});
      }
      function column(pitches,sign,fifths) {
        const notes=[];
        for(const p of pitches.sort((a,b)=>a.step-b.step)){
          const y=yFor(0,sign,p.step),acc=accidentalFor(p,fifths)!==null;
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
      let rows=parts.map(({sign,items,fifths},i)=>{
        const lists=[target,played].map(list=>list.filter(p=>p.staff===i));
        const octaves=lists[0].length ? shiftOf(items.find(g=>g.at===current.at && g.pitches.some(p=>!p.held))) : 0;
        const cols=lists.map(pitches=>column(shifted({pitches},octaves).pitches,sign,fifths));
        const ys=cols.flatMap(c=>c.notes.map(p=>p.y));
        const above=Math.max(28,...ys.map(y=>12-y)),below=Math.max(29,...ys.map(y=>12+y));
        return {sign,cols,above,below,octaves,fifths};
      });
      if(rows.some(r=>r.octaves))rows=rows.filter(r=>r.cols.some(c=>c.notes.length));
      const height=rows.reduce((h,r)=>h+r.above+r.below,0)+12*(rows.length-1);
      const bands=rows.filter(r=>r.octaves).length*17;
      const width=Math.max(...rows.map(r=>keyWidth(r.fifths)));
      const scale=Math.min(rows.length===1?1.75:1.33,(162-bands)/height,75/(28+width));
      const divider=112;
      let top=(172-height*scale-bands)/2;
      for(const {sign,cols,above,below,octaves,fifths} of rows) {
        if(octaves>0){octaveLine(octaves,35,184,top);top+=17;}
        const mid=Math.round(top+above*scale);
        const end=top+(above+below)*scale;
        for(let y=Math.round(top);y+4<end;y+=7)g.fillRect(divider,y,1,4);
        top=end;
        if(octaves<0){octaveLine(octaves,35,184,top+3);top+=17;}
        top+=12*scale;
        staff(mid,sign,null,false,scale,fifths);
        cols.forEach(({notes,width},side)=>{
          const start=side?divider+2:9+(27+keyWidth(fifths))*scale,end=side?192:divider-2;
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
      finish(barName(current)+'，第 '+current.beat+' 拍。左边应弹 '+names(target)+
        '，右边实弹 '+names(played)+'，错音 '+names(played.filter(p=>!matched.includes(p.n)))+
        '，还差 '+names(waiting));
    }
    function guide(score,session) {
      const {current,matched,mistakes}=session;
      const {parts}=score.lines[current.line];
      paintBase();
      if(mistakes.length) return guideComparison(parts,session);
      let rows=parts.map(part=>({sign:part.sign,fifths:part.fifths,...writtenColumn(part,current.at,true)}));
      if(rows.some(r=>r.octaves))rows=rows.filter(r=>r.items.some(item=>item.pitches.length));
      rows.forEach(({sign,items,octaves,fifths},i)=>{
        const single=rows.length===1,top=single?8:i*100+3,bottom=single?192:i*100+97;
        const row=fitRow(sign,[{x:109,octaves:0,items}],top+(octaves>0?20:0),
          bottom-(octaves<0?20:0),Math.min(single?1.65:1.27,80/(28+keyWidth(fifths))));
        octaveLine(octaves,57,164,octaves>0?top+7:bottom-21);
        staff(row.mid,sign,null,false,row.scale,fifths);
        drawColumn(109,row,()=>drawVoices(items,sign,fifths));
        const pitches=items.flatMap(item=>item.pitches);
        if(pitches.length && pitches.every(p=>matched.includes(p.n))){
          drawColumn(160,row,()=>{line(-6,0,-2,4,2.4);line(-2,4,6,-6,2.4);});
        }
      });
      const notes=keys=>keys.map(n=>root.InkScore.written(current.pitches.find(v=>v.n===n))).join('、');
      finish(barName(current)+'，第 '+beatText(current.beat)+' 拍'+tupletLabel(current.tuplet)+'。应弹 '+notes(current.notes)+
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
      label('原谱',14);label('实弹',111);
      text(barName(l),190,14,12,'"Noto Sans CJK SC",sans-serif',600,'right');
      const tag=({wrong:'错音',miss:'漏音',extra:'多音'})[issue.type] ||
        ((issue.shift>0?'+':'')+issue.shift+' ms');
      text(tag,190,111,12,'"Noto Sans CJK SC",sans-serif',600,'right');
      const pairs=columns.map((r,j)=>{
        const min=56+Math.round(.82*keyWidth(st.fifths));
        const x=columns.length===1?Math.max(114,min):Math.round(min+j*(175-min)/(columns.length-1));
        const original=r.a?.pitches.filter(p=>p.staff===hand)||[];
        const source=r.a?writtenColumn(st,r.a.at):{items:[],octaves:0};
        const played=[];
        for(const n of r.b?.notes||[]){
          const match=r.a?.pitches.find(p=>p.n===n);
          const change=r.edits.find(e=>e.got===n);
          if((match?.staff??partOf(r,change||{}))!==hand)continue;
          played.push(match||pitchOf(n,st.fifths<0||original.some(q=>q.alter<0)));
        }
        const {items:voices,octaves}=source;
        const actual=shifted({pitches:played},octaves);
        return {x,octaves,items:[...voices,actual],voices,actual,highlight:r===target};
      });
      // A shared scale and octave mark keep the performed interval visible.
      const beams=prepareBeams(sign,pairs);
      const top=fitRow(sign,pairs,20,91);
      const bottom=fitRow(sign,pairs,117,188,1,false);
      staff(top.mid,sign,null,false,top.scale,st.fifths);
      staff(bottom.mid,sign,null,false,bottom.scale,st.fifths);
      g.fillRect(7,98,186,1);
      const timed=issue.shift!=null;
      for(const {x,voices,actual:played,highlight} of pairs){
        const written=voices.flatMap(item=>item.pitches);
        drawColumn(x,top,()=>{
          drawVoices(voices,sign,st.fifths,highlight?(timed?written.find(p=>!p.held)?.n:issue.want):null);
          if(highlight && issue.type==='extra' && !voices.length)mark(0,0,true);
        });
        drawColumn(x,bottom,()=>{
          group(0,0,sign,played,highlight?(timed?played.pitches[0]?.n:issue.got):null,true,st.fifths);
          if(highlight && issue.type==='miss'){
            const step=written.find(p=>p.n===issue.want)?.step??middle(sign);
            mark(0,yFor(0,sign,step),true);
          }
        });
        if(highlight){
          g.beginPath();g.moveTo(x-4,93);g.lineTo(x+4,93);g.lineTo(x,98);g.closePath();g.fill();
        }
      }
      drawBeams(beams,top);
      finish('上行是原谱，下行是实弹。'+desc);
    }
    return {guide,practice,review,setUnfolded(value){unfolded=!!value;}};
  }
  root.InkEngraver=engraver;
})(globalThis);
