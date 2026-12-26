/* Only the local page can request MIDI, in response to an explicit button press. */
(function(root){
  root.attachKeyboard = function(ui, record, fail, clear, onRaw, onPortChange) {
    let midi=null, port=null;
    const label=ui.midiLabel||ui.midi;
    const notifyPort=name=>{ if(onPortChange) onPortChange(name||''); };
    const release=()=>{
      if(port){port.onmidimessage=null;port.close().catch(()=>{});port=null;}
      notifyPort('');
    };
    const select=()=>{
      release();clear();
      port=midi.inputs.get(ui.inputPort.value);
      if(port){
        const portName=port.name||'MIDI 钢琴';
        notifyPort(portName);
        port.onmidimessage=({data,timeStamp})=>{
          if(onRaw) onRaw(data,timeStamp,portName);
          if((data[0]&240)===144 && data[2]>0) record(data[1],timeStamp);
        };
      }
    };
    function update(){
      const inputs=Array.from(midi.inputs.values());
      const saved=port?.id;
      ui.inputPort.replaceChildren();
      for(const p of inputs)ui.inputPort.add(new Option(p.name||'MIDI 钢琴',p.id));
      ui.live.hidden=!inputs.length;
      if(!inputs.length){release();fail('未找到 MIDI 输入。连接钢琴后会自动重新检测。');return;}
      if(saved && midi.inputs.has(saved)){ui.inputPort.value=saved;return;}
      const preferred=inputs.find(p=>/FP[- ]?30X/i.test(p.name));
      if(preferred)ui.inputPort.value=preferred.id;
      select();
    }
    ui.inputPort.addEventListener('change',select);
    ui.midi.hidden=false;
    ui.midi.addEventListener('click',async()=>{
      clear();
      if(midi){
        midi.onstatechange=null;release();midi=null;ui.live.hidden=true;
        label.textContent='连接钢琴';return;
      }
      if(!navigator.requestMIDIAccess){fail('这里无法使用 Web MIDI。请用支持的浏览器打开本机页面，或导入演奏 MIDI。');return;}
      ui.midi.disabled=true;
      try{
        midi=await navigator.requestMIDIAccess({sysex:false});
        label.textContent='断开钢琴';
        midi.onstatechange=update;update();
      }catch(e){fail('未获得 MIDI 输入。可检查浏览器的 MIDI 权限，或直接导入演奏。');}
      finally{ui.midi.disabled=false;}
    });
    window.addEventListener('pagehide',()=>{if(midi)midi.onstatechange=null;release();});
  };
})(globalThis);
