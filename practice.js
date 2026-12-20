/* Practice state is independent of input device, DOM and audio. */
(function (root) {
  'use strict';
  const {groupPlayed}=root.InkCompare;
  const chordWindowMs=68;

  // A bar can span several printed lines, and printed numbers can repeat.
  function forBars(score, ids) {
    if (ids===null) return score.events;
    const wanted=new Set(ids);
    return score.events.filter(e=>wanted.has(e.bar));
  }
  function problemBars(result) {
    return [...new Set(result.issues.map(issue=>issue.row.anchor.bar))];
  }
  // Keep the paper preview, audition and comparison on exactly the same range.
  function range(score,scope) {
    const [unit,value]=scope.split('-'),id=Number(value);
    if (unit==='page') return {...score,events:score.pages[id].events,pages:[score.pages[id]]};
    if (unit!=='bar') return score;
    const pages=[];
    for (const page of score.pages) {
      const lines=page.lines.filter(line=>line.id===id);
      if (lines.length) pages.push({lines,events:lines.flatMap(l=>l.events)});
    }
    return {...score,events:forBars(score,[id]),pages};
  }

  class Guide {
    constructor(events) {
      this.events=events;
      this.index=0;
      this.matched=[];
      this.mistakes=[];
      this.wrongMs=null;
      this.errors=0;
      this.history=[];
    }
    get current() { return this.events[this.index]; }
    get wrong() { return this.mistakes.at(-1) ?? null; }
    get pending() {
      return this.current?.notes.filter(n=>!this.matched.includes(n)) || [];
    }
    press(note,ms) {
      if (!this.current || this.matched.includes(note)) return;
      const {index,matched,mistakes,wrongMs,errors}=this;
      this.history.push({index,matched,mistakes,wrongMs,errors});
      // The first incorrect attack anchors the chord. Correct keys may be
      // supplied much later, or immediately after a wrong key in either hand.
      const together=mistakes.length && Number.isFinite(ms) && Number.isFinite(wrongMs)
        && ms>=wrongMs && ms-wrongMs<=chordWindowMs;
      if (!this.current.notes.includes(note)) {
        if (together && !mistakes.includes(note)) {
          this.mistakes=[...mistakes,note].slice(-10);
        } else {
          this.mistakes=[note];
          this.wrongMs=ms;
        }
        this.errors++;
        return;
      }
      this.matched=[...matched,note];
      const complete=this.matched.length===this.current.notes.length;
      if (!together || complete) this.mistakes=[];
      if (complete) {
        this.index++;
        this.matched=[];
      }
    }
    undo() {
      if (this.history.length) Object.assign(this,this.history.pop());
    }
  }

  class Take {
    constructor(windowMs=chordWindowMs) {
      this.keys=[];
      this.windowMs=windowMs;
      this.stack=false;
    }
    get played() { return groupPlayed(this.keys,this.windowMs); }
    press(note,ms,simulated=false) {
      // A click is its own onset unless the player explicitly builds a chord.
      // Real piano keys are grouped later using the MIDI time window.
      const join=simulated && this.stack && this.keys.length>0;
      if (join) ms=this.played.at(-1).ms;
      this.keys.push({note,ms,separate:simulated && !join});
      this.stack=false;
    }
    undo() {
      this.stack=false;
      this.keys.pop();
    }
  }

  root.InkPractice={Guide,Take,forBars,problemBars,range};
  if (typeof module!=='undefined' && module.exports) module.exports=root.InkPractice;
})(globalThis);
