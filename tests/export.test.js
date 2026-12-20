const {test}=require('node:test');
const assert=require('node:assert/strict');
const {demo,exportCard,cardFilename,beatText,tupletLabel}=require('../score.js');
const card=score=>JSON.parse(exportCard(score));

test('optional ratio is a display hint, independent of full precision card beats',()=>{
  const score=demo();
  score.events[1].beat=1+1/3;
  score.events[1].tuplet=[3,2];
  const event=card(score).measures[0].events[1];
  assert.deepEqual(event,{beat:1+1/3,right:[62],left:[],tuplet:[3,2]});
  assert.equal(beatText(event.beat),'1+1/3');
  assert.equal(beatText(1+85/256),'1.332');
  assert.equal(beatText(2.125),'2.125');
  assert.equal(tupletLabel(event.tuplet),'三连音');
  for(const bad of [true,[],[3],[0,2],[2,-1],[3,2.5],[256,128],[3,2,1]]){
    score.events[1].tuplet=bad;
    assert.throws(()=>exportCard(score),/连音组/);
  }
});
test('special written value must identify an unambiguous note and staff',()=>{
  const score=demo(true),first=score.events[0];
  first.value=[32,0,1];
  assert.deepEqual(card(score).measures[0].events[0].value,[32,0,1]);
  for(const bad of [true,[],[4],[32,0],[3,0,0],[0,2,0],[4,0,0],[4,5,0],[32,0,3]]){
    first.value=bad;
    assert.throws(()=>exportCard(score),/时值/);
  }
});

test('both arrangements export as distinct v1 files with the original tempo and all measures',()=>{
  for(const grand of [false,true]){
    const score=demo(grand),snapshot=JSON.stringify(score);
    const data=card(score), title='晨光练习曲 '+(grand?'双手版':'单手版');
    assert.equal(data.title,title);
    assert.equal(cardFilename(score),title+'.json');
    assert.equal(data.version,1);
    assert.equal(data.bpm,80);
    assert.equal(exportCard(score),JSON.stringify(data));
    assert.deepEqual(data.measures.map(m=>m.number),[1,2,3,4]);
    assert.deepEqual(data.measures.flatMap(m=>m.events.map(e=>e.right[0])),score.events.map(e=>e.pitches[0].n));
    assert.deepEqual(data.measures[0].events[0],{beat:1,right:[60],left:grand?[48]:[]});
    assert.deepEqual(data.measures[0].events[1],{beat:2,right:[62],left:[]});
    assert.equal(JSON.stringify(score),snapshot);
  }
});

test('split measures, rests, fractional beats and bass-only music retain their musical positions',()=>{
  const bass={id:1,num:6,den:8,parts:[{sign:'F'}]};
  const score={
    title:'小步舞曲',tempo:72,
    lines:[{...bass,id:0,num:3,den:4},bass,bass],
    events:[
      {line:1,bar:1,beat:1.5,pitches:[{staff:0,n:55},{staff:0,n:48}]},
      {line:2,bar:1,beat:5,pitches:[{staff:0,n:61}]}
    ]
  };
  assert.deepEqual(card(score),{
    version:1,title:'小步舞曲',bpm:72,measures:[
      {number:1,time:[3,4],events:[]},
      {number:2,time:[6,8],events:[
        {beat:1.5,right:[],left:[48,55]},
        {beat:5,right:[],left:[61]}
      ]}
    ]
  });
});

test('two staves retain their assignments across middle C and sort chords by pitch',()=>{
  const score=demo(true);
  score.events[0].pitches=[{staff:0,n:59},{staff:1,n:64},{staff:0,n:54},{staff:0,n:59}];
  assert.deepEqual(card(score).measures[0].events[0],{beat:1,right:[54,59],left:[64]});
});

test('titles and FAT filenames fit their UTF-8 limits without partial characters or path separators',()=>{
  const score=demo();
  delete score.arrangement;
  score.title=' ../乐谱:小星星?*|<>"/\\\n\t'+'🎵曲'.repeat(30);
  const {title}=card(score),file=cardFilename(score);
  assert.ok(Buffer.byteLength(title)<=96 && Buffer.byteLength(file)<=96);
  assert.doesNotMatch(title,/[\x00-\x1f\x7f-\x9f\uFFFD]/);
  assert.doesNotMatch(file,/^[. ]|[<>:"/\\|?*\uFFFD]/);
  assert.match(file,/\.json$/);
  assert.equal(Buffer.from(file).toString(),file);
  assert.equal(Buffer.from(title).toString(),title);
  score.title='\t\x00';
  assert.equal(card(score).title,'练习曲');
  score.title='CoN';
  assert.equal(cardFilename(score),'_CoN.json');
});

test('a pickup spanning pages keeps original bar numbers and deduplicates unisons before the five-key limit',()=>{
  const s=demo(),[first,second]=s.lines;
  const line={...first,pickup:true,label:'0'};
  const pitches=[60,61,62,63,64,64].map((n,i)=>({n,voice:i===5?'2':'1',staff:0}));
  const events=[{...s.events[0],beat:4,pitches},{...s.events[1],beat:4.5,line:1},
    {...s.events[4],line:2}];
  const data=card({...s,lines:[line,line,{...second,label:'1'}],events});
  assert.deepEqual(data.measures.map(m=>m.number),[0,1]);
  assert.equal(data.measures[0].pickup,true);
  assert.equal(data.measures[1].pickup,undefined);
  assert.deepEqual(data.measures[0].events.map(e=>e.beat),[4,4.5]);
  assert.deepEqual(data.measures[0].events[0].right,[60,61,62,63,64]);
  assert.equal(pitches.length,6);
});

test('invalid event groups, tempo, meter and beat order fail before download',()=>{
  const score=demo();
  assert.throws(()=>exportCard({...score,tempo:12}),/BPM/);
  score.lines[0].den=3;
  assert.throws(()=>exportCard(score),/拍号/);
  score.lines[0].den=4;
  const first=score.events[0];
  first.beat=2;
  assert.throws(()=>exportCard(score),/拍点/);
  first.beat=1;
  first.pitches=[{staff:0,n:109}];
  assert.throws(()=>exportCard(score),/音高/);
  first.pitches=[];
  assert.throws(()=>exportCard(score),/和弦/);
  first.pitches=Array.from({length:6},(_,i)=>({staff:0,n:60+i}));
  assert.throws(()=>exportCard(score),/和弦/);
});

test('SD reader limits cap event count, measure count and encoded file size',()=>{
  const score=demo();
  const line=score.lines[0],event=score.events[0];
  score.events=Array.from({length:257},(_,i)=>({...event,beat:1+i/16}));
  assert.throws(()=>exportCard(score),/音组/);
  score.lines=Array.from({length:1501},(_,id)=>({...line,id}));
  assert.throws(()=>exportCard(score),/1500/);
  score.lines.pop();
  score.events=score.lines.flatMap(({id})=>Array.from({length:12},(_,i)=>
    ({...event,bar:id,line:id,beat:1+i/4})));
  assert.throws(()=>exportCard(score),/512 KiB/);
});

test('bundled single and grand card examples match the web exporter',()=>{
  const fs=require('node:fs'),path=require('node:path');
  for(const grand of [false,true]){
    const file=path.join(__dirname,'../firmware/ble_midi_monitor/sdcard/scores',grand?'02.json':'01.json');
    assert.equal(fs.readFileSync(file,'utf8').trim(),exportCard(demo(grand)));
  }
});

test('unmetered grace attacks precede the main beat and never replace it',()=>{
  const score=demo(),first=score.events[0];
  const grace={...first,grace:true,pitches:[{staff:0,n:95}]};
  const events=[grace,grace,first];
  const cardScore=card({...score,events});
  assert.deepEqual(cardScore.measures[0].events,[
    {beat:1,right:[95],left:[],grace:true},
    {beat:1,right:[95],left:[],grace:true},
    {beat:1,right:[60],left:[]}
  ]);
  assert.throws(()=>card({...score,events:[grace]}),/倚音/);
  assert.throws(()=>card({...score,events:[grace,score.events[1]]}),/拍点/);
  assert.throws(()=>card({...score,events:[first,first]}),/拍点/);
});

test('card notation preserves both clefs, key signatures, enharmonics and a deliberate absence of 8va',()=>{
  const score=demo(true),part=score.lines[0].parts;
  part[0].sign='F';part[1].sign='G';
  part[0].fifths=-2;part[1].fifths=3;
  part[0].items[0].octaves=1;
  part[1].items[0].octaves=-1;
  const first=score.events[0];
  first.pitches=[{staff:0,n:70,step:34,alter:-1},{staff:1,n:59,step:28,alter:-1},
    {staff:0,n:72,step:34,alter:1}];
  const m=card(score).measures[0];
  assert.equal(m.clefs,'FG');
  assert.deepEqual(m.fifths,[-2,3]);
  assert.deepEqual(m.events[0],{beat:1,right:[70,72],left:[59],spell:'bb#',octaves:[1,-1]});
  part[0].sign='G';part[1].sign='F';
  part[0].items[0].octaves=0;
  first.pitches=[{staff:0,n:88,step:44,alter:0}];
  assert.deepEqual(card(score).measures[0].events[0].octaves,[0,0]);
  part[1].fifths=8;
  assert.throws(()=>exportCard(score),/调号/);
});

test('the key signature supplies F sharp and C sharp, with a natural when the alteration is cancelled',()=>{
  const {pitchOf,keyAlter,accidentalFor}=require('../score.js');
  assert.equal(accidentalFor(pitchOf(66),2),null);
  assert.equal(accidentalFor(pitchOf(61),2),null);
  assert.equal(accidentalFor(pitchOf(60),2),0);
  assert.equal(accidentalFor(pitchOf(70,true),-1),null);
  assert.equal(accidentalFor(pitchOf(70,true),0),-1);
  for(let i=0;i<=7;i++) {
    const degrees=[0,1,2,3,4,5,6].map(d=>28+d);
    assert.equal(degrees.filter(d=>keyAlter(i,d)===1).length,i);
    assert.equal(degrees.filter(d=>keyAlter(-i,d)===-1).length,i);
  }
});
