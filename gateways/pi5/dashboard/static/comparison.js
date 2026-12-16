// Copyright 2026 Jonathan Yantis. MIT.
'use strict';

const byId = id => document.getElementById(id);
const write = (id, value) => { byId(id).textContent = value; };
const number = new Intl.NumberFormat(undefined, {maximumFractionDigits: 3});
const time = new Intl.DateTimeFormat(undefined, {hour:'numeric', minute:'2-digit', second:'2-digit'});
const us = value => Number.isFinite(value) ? number.format(value / 1000) + ' µs' : '—';
const count = value => number.format(value);
const windowControl = byId('comparison-window');
const bleMetric = byId('ble-metric');
const plots = [
  {id:'delta', key:'delta', color:'--indigo'},
  {id:'servo', key:'servo', color:'--good'},
  {id:'pps', key:'pps', color:'--indigo'},
  {id:'fit', key:'fit', color:'--good', positive:true}
];
let rows = [];
let range = null;
let pin = null;
let paired = false;
let lastRun = null;
let request = 0;

function elapsed(seconds) {
  const value = Math.max(0, Math.floor(seconds || 0));
  return Math.floor(value / 60) + ':' + String(value % 60).padStart(2, '0');
}

function state(id, title, detail, good) {
  write(id+'-state', title);
  byId(id+'-state').dataset.state = good ? 'good' : 'wait';
  write(id+'-detail', detail);
}

function message(value) {
  byId('comparison-message').hidden = !value;
  write('comparison-message', value || '');
}

function statistics(key) {
  const values = rows.map(row => row[key]).filter(Number.isFinite);
  const n = values.length;
  if (!n) return [0, null, null, null, null];
  const absolute = values.map(Math.abs).sort((a,b) => a-b);
  return [n, values.reduce((a,b) => a+b, 0)/n,
    Math.sqrt(values.reduce((a,b) => a+b*b, 0)/n), absolute[Math.ceil(.99*n)-1], absolute.at(-1)];
}

function renderStats() {
  const body = byId('comparison-stats');
  const metrics = [['delta','Clock difference'],['servo','PTP receive offset'],['bracket','PHC read bracket']];
  body.replaceChildren(...metrics.map(([key,label]) => {
    const tr = document.createElement('tr');
    const heading = document.createElement('th');
    heading.scope = 'row'; heading.textContent = label; tr.append(heading);
    const [n,...values] = statistics(key);
    for (const datum of [count(n), ...values.map(us)]) {
      const td = document.createElement('td'); td.textContent = datum; tr.append(td);
    }
    return tr;
  }));
}

function roundedBound(value) {
  const scale = 10 ** Math.floor(Math.log10(Math.max(10,value)));
  const ticks = [1,2,2.5,5,10];
  return scale * ticks.find(factor => factor*scale >= value);
}

function nearest(at) {
  if (!rows.length) return null;
  let lo = 0, hi = rows.length-1;
  while (lo < hi) {
    const middle = Math.floor((lo+hi)/2);
    if (rows[middle].t < at) lo=middle+1; else hi=middle;
  }
  return lo>0 && at-rows[lo-1].t < rows[lo].t-at ? lo-1 : lo;
}

function renderPlot(plot) {
  const canvas = byId(plot.id+'-plot');
  const ctx = canvas.getContext('2d');
  const width = canvas.clientWidth, height = canvas.clientHeight;
  if (!width || !height) return;
  const ratio = window.devicePixelRatio || 1;
  canvas.width=Math.round(width*ratio); canvas.height=Math.round(height*ratio);
  ctx.scale(ratio, ratio);
  const colors = getComputedStyle(document.documentElement);
  const palette = key => colors.getPropertyValue(key).trim();
  const left = width<420 ? 57 : 66, right = width-12, top=12, bottom=height-28;
  const key=plot.id==='fit' ? bleMetric.value : plot.key;
  const values=rows.map(row => row[key]).filter(Number.isFinite);
  const end=range?.end || Date.now(), start=range?.start || end-5000;
  const span=Math.max(1000,end-start);
  const x=at=>left+(at-start)/span*(right-left);
  const extent=roundedBound(Math.max(10,...values.map(Math.abs)));
  const allNegative=values.length && Math.max(...values)<0;
  const allPositive=values.length && Math.min(...values)>0;
  const low=plot.positive || allPositive ? 0 : -extent;
  const high=allNegative && !plot.positive ? 0 : extent;
  const y=value=>bottom-(value-low)/(high-low)*(bottom-top);
  ctx.font='11px system-ui';
  ctx.textBaseline='middle';
  ctx.textAlign='right';
  if (paired && ['delta','servo'].includes(plot.key)) {
    ctx.fillStyle=palette('--wait-bg');
    for (const row of rows) {
      if (!row.eligible)
        ctx.fillRect(x(row.t),top,Math.max(1,x(row.t+1000)-x(row.t)),bottom-top);
    }
  }
  for (const val of [low,(low+high)/2,high]) {
    ctx.strokeStyle=val===0 ? palette('--muted') : palette('--line');
    ctx.lineWidth=val===0 ? .8 : .6;
    ctx.beginPath(); ctx.moveTo(left,y(val)); ctx.lineTo(right,y(val)); ctx.stroke();
    ctx.fillStyle=palette('--muted'); ctx.fillText(us(val),left-6,y(val));
  }
  const ticks=width<420 ? 3 : 5;
  for (let i=0; i<ticks; i++) {
    const at=start+span*i/(ticks-1), column=x(at);
    ctx.fillStyle=palette('--muted');
    ctx.textAlign=i===0?'left':i===ticks-1?'right':'center';
    ctx.fillText(time.format(at),column,height-10);
  }
  if (!values.length) {
    ctx.textAlign='center';
    ctx.fillStyle=palette('--muted');
    ctx.fillText(paired ? 'No eligible observations in this window' : 'Waiting for observations',
      (left+right)/2,(top+bottom)/2-10);
    write(plot.id+'-readout', 'No measurement available');
    return;
  }
  ctx.save();
  ctx.beginPath(); ctx.rect(left-1,top-1,right-left+2,bottom-top+2); ctx.clip();
  ctx.strokeStyle=palette(plot.color); ctx.fillStyle=ctx.strokeStyle; ctx.lineWidth=1.3;
  let previous=null;
  ctx.beginPath();
  for (const row of rows) {
    const v=row[key];
    if (!Number.isFinite(v)) { previous=null; continue; }
    if (previous && (!paired || row.t-previous.t <= 2000) && row.scope?.[key]===previous.scope?.[key]) {
      ctx.lineTo(x(row.t),y(v));
    } else {
      ctx.moveTo(x(row.t),y(v));
      ctx.fillRect(x(row.t)-1,y(v)-1,2,2);
    }
    previous=row;
  }
  ctx.stroke();
  const selected=pin===null ? rows.findLast(row => Number.isFinite(row[key])) : rows[nearest(pin)];
  if (selected && pin!==null) {
    ctx.strokeStyle=palette('--muted');
    ctx.setLineDash([3,3]);
    ctx.beginPath(); ctx.moveTo(x(selected.t),top); ctx.lineTo(x(selected.t),bottom); ctx.stroke();
    if (Number.isFinite(selected[key])) {
      ctx.beginPath();ctx.arc(x(selected.t),y(selected[key]),3,0,2*Math.PI);ctx.fill();
    }
  }
  ctx.restore();
  const bracket=plot.key==='delta' && Number.isFinite(selected.bracket) ? ' · read bracket '+us(selected.bracket) : '';
  write(plot.id+'-readout', time.format(selected.t)+' · '+(Number.isFinite(selected[key]) ? us(selected[key]) : 'No eligible observation')+bracket);
}

function redraw() { for (const plot of plots) renderPlot(plot); }

function projected(pairedRows, historyRows) {
  const seen = new Set();
  if (pairedRows.length) return pairedRows.map(row => {
    const eligible = row.eligible && row.local_pps_disciplined && row.peer_verified;
    const bracket = eligible && row.bracket_ns >= 0 && row.bracket_ns <= 100000 && Number.isFinite(row.residual_ns);
    const servo = Number(row.offsetFromMaster);
    const firstPps = row.local_pps_disciplined && Number.isInteger(row.pps_sequence) && !seen.has(row.pps_sequence);
    if (firstPps) seen.add(row.pps_sequence);
    return {t:row.t_ms, eligible, delta:bracket ? -row.residual_ns : null,
      servo:eligible && row.offsetFromMaster != null && Number.isFinite(servo) ? servo : null,
      bracket:bracket ? row.bracket_ns : null, pps:firstPps ? row.pps_phase_ns : null, fit:row.receiver_rms_ns,
      chrony:row.local_pps_disciplined && Number.isFinite(row.chrony_rms_s) ? row.chrony_rms_s*1e9 : null};
  });
  return historyRows.map(row => ({t:row.at_ms, pps:row.pps_phase_ns, fit:row.fit_rms_ns, chrony:row.tracking_rms_ns,
    scope:{pps:row.series_segments?.pps ?? row.segment, fit:row.series_segments?.receiver ?? row.segment,
      chrony:row.series_segments?.tracking ?? row.segment}}));
}

async function json(path) {
  const response = await fetch(path, {cache:'no-store',signal:AbortSignal.timeout(6000)});
  if (!response.ok) throw Error('Status feed unavailable');
  return response.json();
}

async function refresh() {
  const selected = ++request;
  const duration = Number(windowControl.value);
  try {
    const [comparison,status]=await Promise.all([json('/api/comparison?seconds='+duration),json('/api/status')]);
    const live = status.ethernet_bench?.live || {};
    const run = comparison.run;
    const cutoff = (comparison.end_ms || Date.now())-duration*1000;
    const historyWindow = duration===900 ? 1800 : duration;
    let historyRows=[];
    if (!run && !comparison.rows.length) {
      try { historyRows=(await json('/api/history?seconds='+historyWindow)).points || []; }
      catch { /* The separate state feed can still report acquisition. */ }
    }
    if (selected!==request) return;
    if (lastRun!==run?.run) { pin=null; lastRun=run?.run; }
    const ble=status.chain || {};
    const bleCurrent=!status.stale && ble.pps_disciplined;
    const rms=status.tracking?.tracking_rms_ns;
    state('ble',status.stale ? 'Telemetry stale' : bleCurrent ? 'PPS disciplined' :
      ble.chrony_holdover ? 'PPS holdover' : 'Acquiring source',
      bleCurrent && Number.isFinite(rms) ? 'Chrony RMS '+us(rms) : status.stale ? 'Waiting for telemetry' : ble.summary || 'Source unavailable',bleCurrent);
    const delay=Number(live.peerMeanPathDelay ?? live.meanPathDelay);
    state('wire',live.peer_verified ? 'Peer locked' : live.running ? 'Acquiring peer' :
      status.ethernet_link ? 'Link up' : 'Link unavailable',
      live.peer_verified && delay>0 ? 'P2P delay '+count(delay)+' ns' : live.running ? 'L2/P2P · domain 24' : 'Paired test inactive',Boolean(live.peer_verified));
    const runState={running:'Recording',acquiring:'Acquiring',complete:'Window complete',stopped:'Stopped early',stale:'Run feed stale'};
    state('run',runState[run?.state] || 'Waiting for a run',
      run ? elapsed(run.elapsed_s)+' / '+elapsed(run.target_s) : '30-minute bench window',run?.state==='running'||run?.state==='complete');
    message(run?.state==='stopped' ? run.reason || 'A timing guard ended the run.' :
      run?.state==='stale' ? 'The paired run stopped reporting. The chart shows its last observations.' : '');
    paired=Boolean(run);
    const historyEnd=historyRows.at(-1)?.at_ms;
    rows=projected(comparison.rows,historyRows).filter(row=>row.t>=(paired ? cutoff : (historyEnd ?? Date.now())-duration*1000));
    range=rows.length ? {start:Math.min(rows[0].t,rows.at(-1).t-1000),end:rows.at(-1).t} : null;
    if(pin!==null && range && pin<range.start)pin=null;
    const n=rows.filter(row=>row.eligible).length;
    write('sample-count',paired ? count(n)+' / '+count(rows.length)+' eligible' : 'No paired run');
    write('window-caption',run?.state==='complete' ? 'Completed run · '+new Date(run.started_ms).toLocaleString() :
      paired ? 'One observation per second on the receiving Pi.' : 'Requires the GPS Pi as the Ethernet server and this Pi as the PTP client.');
    write('source-caption',paired ? 'Same capture window as the paired comparison.' : 'Recorded BLE history for the selected window.');
    byId('comparison-export').hidden=!run;
    renderStats();
    redraw();
  } catch {
    if(selected!==request)return;
    state('ble','Feed unavailable','Waiting for telemetry',false);
    state('wire','Feed unavailable','Waiting for link status',false);
    state('run','Feed unavailable','Waiting for observations',false);
    message('The dashboard stopped receiving updates. Retained plots show the last observation times.');
  }
}

for (const plot of plots) {
  const canvas=byId(plot.id+'-plot');
  canvas.addEventListener('pointermove', event => {
    if (!range || event.pointerType==='touch') return;
    const width=canvas.clientWidth, left=width<420 ? 57 : 66;
    const proportion=Math.max(0,Math.min(1,(event.offsetX-left)/(width-left-12)));
    pin=range.start+(range.end-range.start)*proportion;
    redraw();
  });
  canvas.addEventListener('click', event => {
    if (!range) return;
    const width=canvas.clientWidth, left=width<420 ? 57 : 66;
    const p=Math.max(0,Math.min(1,(event.offsetX-left)/(width-left-12)));
    pin=range.start+(range.end-range.start)*p;
    redraw();
  });
  canvas.addEventListener('keydown', event => {
    if (!rows.length || !['ArrowLeft','ArrowRight','Home','End','Escape'].includes(event.key)) return;
    event.preventDefault();
    const index=pin===null ? rows.length-1 : nearest(pin);
    if (event.key==='Escape' || event.key==='End') pin=null;
    else if (event.key==='Home') pin=rows[0].t;
    else pin=rows[Math.max(0,Math.min(rows.length-1,index+(event.key==='ArrowLeft'?-1:1)))].t;
    redraw();
  });
}
windowControl.addEventListener('change',()=>{pin=null;refresh();});
bleMetric.addEventListener('change',()=>{
  const chrony = bleMetric.value==='chrony';
  write('fit-heading', chrony ? 'Chrony tracking RMS' : 'M-HAT fit RMS');
  write('fit-caption', chrony ? 'System-clock servo estimate.' : 'Receiver model residual.');
  redraw();
});
new ResizeObserver(redraw).observe(byId('main'));
refresh();
setInterval(refresh,5000);
