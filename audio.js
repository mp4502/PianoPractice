(function (root) {
  'use strict';
  // Keep long scores cheap to preview. Only schedule the next short window.
  function audio(fail) {
    let context=null, playing=null;
    function stop() {
      if (!playing) return;
      const {timer,output,button,caption}=playing;
      clearTimeout(timer);
      output.gain.setTargetAtTime(0,context.currentTime,.009);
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
        playing={output,button};
        if (button) {
          playing.caption=button.querySelector('span').textContent;
          button.querySelector('span').textContent='停止试听';
          button.dataset.icon=button.querySelector('use').getAttribute('href');
          button.querySelector('use').setAttribute('href','#stop');
        }
        let i=0;
        function schedule() {
          const now=context.currentTime;
          while (i<events.length && start+events[i][1]/1000<=now+.32) {
            const [pitches,ms]=events[i++];
            const t=start+ms/1000;
            if (t<now-.08) continue;
            for (const n of pitches) for (const [ratio,a] of [[1,.105],[2,.032],[3,.014]]) {
              const osc=context.createOscillator(),gain=context.createGain();
              osc.frequency.value=440*ratio*Math.pow(2,(n-69)/12);
              gain.gain.setValueAtTime(0,t);
              gain.gain.linearRampToValueAtTime(a/Math.sqrt(pitches.length),t+.008);
              gain.gain.exponentialRampToValueAtTime(.0001,t+1.35/Math.sqrt(ratio));
              osc.connect(gain);gain.connect(output);osc.start(t);osc.stop(t+1.4);
            }
          }
          if (now>start+events.at(-1)[1]/1000+1.35) stop();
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
