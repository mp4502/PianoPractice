(function (root) {
  'use strict';
  // Keep long scores cheap to preview. Only schedule the next short window.
  function audio(fail) {
    let context=null, playing=null;
    function stop() {
      if (!playing) return;
      const {timer,output,button,caption,active}=playing;
      clearTimeout(timer);
      output.gain.setTargetAtTime(0,context.currentTime,.009);
      for(const osc of active)osc.stop(context.currentTime+.08);
      setTimeout(()=>output.disconnect(),120);
      if (button) {
        button.querySelector('span').textContent=caption;
        button.querySelector('use').setAttribute('href',button.dataset.icon);
      }
      playing=null;
    }
    function play(events,button=null) {
      const toggled=button && playing?.button===button;
      stop();
      if (toggled || !events.length) return;
      try {
        const Engine=root.AudioContext||root.webkitAudioContext;
        if (!context) context=new Engine();
        if (context.state==='suspended') context.resume().catch(()=>{
          stop();fail('音频未启用。');
        });
        const output=context.createGain();
        output.connect(context.destination);
        const start=context.currentTime+.02;
        const active=new Set();
        playing={output,button,active};
        if (button) {
          playing.caption=button.querySelector('span').textContent;
          button.querySelector('span').textContent='停止试听';
          button.dataset.icon=button.querySelector('use').getAttribute('href');
          button.querySelector('use').setAttribute('href','#stop');
        }
        let i=0,until=start+events.at(-1)[1]/1000;
        function schedule() {
          const now=context.currentTime;
          while (i<events.length && start+events[i][1]/1000<=now+.32) {
            const [pitches,ms,lengths]=events[i++];
            const t=start+ms/1000;
            if (t<now-.08) continue;
            for (const [j,n] of pitches.entries()) for (const [ratio,a] of [[1,.105],[2,.032],[3,.014]]) {
              const osc=context.createOscillator(),gain=context.createGain();
              osc.frequency.value=440*ratio*Math.pow(2,(n-69)/12);
              gain.gain.setValueAtTime(0,t);
              const peak=a/Math.sqrt(pitches.length),decay=1.35/Math.sqrt(ratio);
              const hold=Number.isFinite(lengths?.[j])?Math.max(.01,lengths[j]/1000):0;
              gain.gain.linearRampToValueAtTime(peak,t+.008);
              // Release short written notes early without truncating the
              // sustained bass in the same onset. Unmeasured input rings out.
              if(hold)gain.gain.exponentialRampToValueAtTime(peak*.1**Math.min(1.5,hold/decay),t+hold);
              const end=t+(hold?hold+.05:decay);
              until=Math.max(until,end);
              active.add(osc);
              osc.onended=()=>active.delete(osc);
              gain.gain.exponentialRampToValueAtTime(.0001,end);
              osc.connect(gain);gain.connect(output);osc.start(t);osc.stop(end+.05);
            }
          }
          if (now>until) stop();
          else playing.timer=setTimeout(schedule,100);
        }
        schedule();
      } catch {
        stop();
        fail('当前环境未启用音频，仍可练习和比对。');
      }
    }
    return {play,stop};
  }
  root.InkAudio=audio;
})(globalThis);
