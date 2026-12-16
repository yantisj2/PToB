/* Copyright 2026 Jonathan Yantis. MIT */
'use strict';
const el = id => document.getElementById(id);
const set = (id, text) => { el(id).textContent = text; };
const value = (x, unit='') => x == null ? '—' : Number(x).toLocaleString('en-US') + unit;
const make = (tag, text) => Object.assign(document.createElement(tag), {textContent:text});
let current, requested, pendingUntil = 0, polling = false;
const dialog = document.querySelector('dialog');
const title = mode => mode === 'receive' ? 'PToB receiver' : 'GM preparation';

function facts(id, rows) {
  el(id).replaceChildren(...rows.map(([name, data]) => {
    const row = document.createElement('div');
    row.append(make('dt',name),make('dd',data));
    return row;
  }));
}

function draw(s) {
  const rx = s.mode === 'receive';
  if (s.phase === 'Blocked') pendingUntil = 0;
  const fresh = s.fresh && s.phase === 'Active';
  const d = fresh ? s.data : {};
  const hot = fresh && s.trial && !s.gm_enabled && d.hot === true;
  const name = d.unit || 'M-HAT';
  const busy = ['Draining','Starting','Selecting'].includes(s.phase);
  current = s.mode;
  if (current === requested && s.phase === 'Active') pendingUntil = 0;
  const switching = busy || Date.now() < pendingUntil;
  el('switch').disabled = !s.mode || switching || Boolean(s.trial);
  set('lockTitle',!fresh ? 'Output state unknown' : d.continuous ? 'Monitored GM session' : s.trial ? 'USB trial in progress' : 'GM announcement locked');
  document.querySelector('.lock svg').hidden = !fresh || Boolean(s.trial);
  set('switch',switching ? 'Switching…' : 'Change direction');
  set('mode',s.mode ? title(current) + (rx ? ' · BLE to GPIO16 PPS' : ' · GPS over Ethernet to M-HAT') : 'Direction unavailable');
  set('version',s.version ? name+' · '+s.version : name);
  if (s.restart_mode) set('version',el('version').textContent+' · On restart: '+title(s.restart_mode));
  set('age',fresh ? 'Sample age '+s.age.toFixed(2)+' s' : 'No current sample');
  const ready = fresh && (rx ? s.selected : d.ready && d.source_dwell && s.ack);
  set('headline',switching ? 'Changing direction' : s.detail || s.reason ||
    (!fresh ? 'Waiting for current telemetry' : rx ? s.summary :
      ready ? 'GPS input qualified in shadow' : d.ready ? 'Checking 60 seconds of continuous timing' : 'Collecting fresh markers'));
  if (s.trial) {
    set('mode',(d.continuous ? 'Monitored GM' : 'Finite GM trial')+' · GPS over Ethernet to BLE');
    set('headline',!fresh ? 'Waiting for current telemetry' : s.gm_enabled ? name+' reports serving' :
      hot ? name+' · HOT standby' : 'GM service running · waiting for election');
  }
  set('guard',!fresh ? 'Check device telemetry before relying on its timing.' :
    s.trial ? 'Radio traffic enabled by a separate USB authorization.' : rx ? 'Only client traffic is permitted. Ethernet stays in client mode.' :
      'No BLE transmission. Source qualification cannot start serving.');
  const steps = !s.mode ? [] : rx ? [
    ['PToB radio',d.following,'Following','Searching','Fresh admission'],
    ['M-HAT clock',d.clock_valid,'Admitted','Acquiring','Receiver clock'],
    ['GPIO16',s.pps,'PPS present','Waiting','Physical pulses'],
    ['System clock',s.selected,'PPS selected','Settling','chrony']
  ] : [
    ['Ethernet PTP',s.port==='SLAVE' && s.ack,'Following GPS','Acquiring','Domain 24 · L2'],
    ['M-HAT timer',d.ready,'Mapped','Settling','16 MHz · GPIO16'],
    ['Source check',d.source_dwell,'Passed','Qualifying','60 s continuous'],
    ['BLE output',false,'','Locked','Passive scan only']
  ];
  if (s.trial) {
    steps[2]=['USB permit',true,'Accepted','',d.continuous ? 'This boot only' : 'Finite trial'];
    steps[3]=['BLE output',s.gm_enabled,'Serving',hot ? 'HOT standby' : 'Standby','Device report'];
  }
  el('flow').replaceChildren(...steps.map(([name,good,yes,no,detail]) => {
    const li = document.createElement('li');
    li.className = fresh ? good ? 'ok' : 'wait' : '';
    li.append(make('span',name),make('strong',fresh ? good ? yes : no : 'Unknown'),make('small',detail));
    return li;
  }));
  set('leftTitle',rx ? 'Receiver clock' : 'Ethernet and timer');
  set('rightTitle',s.trial && d.priority1 != null ? 'GM election' :
    s.trial ? 'Last passive radio counts' : rx ? 'Radio and PPS' : 'Passive BLE and local tests');
  const fit = d.fit || {};
  facts('input',rx ? [
    ['Fit samples',value(fit.samples)],['Fit RMS',value(fit.rms_valid ? fit.rms_ns : null,' ns')],
    ['Clock drift',value(fit.drift_valid ? fit.drift_ppb : null,' ppb')],
    ['Correction age',value(fit.age_valid ? fit.age_ms : null,' ms')],
    ['Receiver uptime',value(d.uptime_ms==null ? null : Math.floor(d.uptime_ms/1000),' s')]
  ] : [
    ['PTP servo offset',value(s.offset,' ns')],['Mean path delay',value(s.path,' ns')],
    ['GM phase adjustment',value(s.gm_phase_ns,' ns')],
    ['Prediction residual',value(d.ready ? d.residual_ns : null,' ns')],
    ['Accepted / rejected',value(d.accepted)+' / '+value(d.rejected)],
    ['Skipped UART reports',value(d.uart_skipped)]
  ]);
  facts('activity',s.trial && d.priority1 != null ? [
    ['Role',s.gm_enabled ? 'Active GM' : hot ? 'HOT standby' : 'Qualifying'],
    ['Priority 1',value(d.priority1)],
    ['Leader',s.gm_enabled ? name : d.leader && !/^0+$/.test(d.leader) ? d.leader : 'Pending'],
    ['Publication boot',d.leader_boot && !/^0+$/.test(d.leader_boot) ? d.leader_boot : '—'],
    ['Standby blocker mask',s.gm_enabled ? '—' : value(d.hot_refusal)]
  ] : rx ? [
    ['Received packets',value(d.rx)],['Authenticated',value(d.authenticated)],
    ['Rejected',value(d.rejected)],['PPS emitted',value(d.pps_emitted)],
    ['Receiver error',value(d.error)]
  ] : [
    ['Incumbent in view',s.trial ? '—' : !fresh ? 'Unknown' : d.incumbent ? 'Observed' : 'Unconfirmed'],
    ['GM7 announcements',value(d.ann_rx)],['Last signed role',value(d.gs_age_ms>=0 ? d.gs_age_ms : null,' ms')],
    ['Frame checks / errors',value(d.codec_ok)+' / '+value(d.codec_fail)],
    ['Local JOIN exchanges',value(d.test_joins)]
  ]);
  el('trace').hidden = rx || !s.events?.length;
  set('denials',Object.values(s.denials||{}).reduce((n,v)=>n+v,0)+' withheld updates this session');
  el('events').replaceChildren(...[...(s.events||[])].reverse().map(e => {
    const li = document.createElement('li');
    const event = e.reason || (e.source_dwell ? 'Continuous source check passed' :
       e.ready ? 'Timer mapped from fresh labels' : e.epoch ? 'Rebuilding timer map · epoch '+e.epoch : 'Waiting for the first GPS label');
    li.append(make('time','+'+e.at.toFixed(2)+' s'),make('span',event));
    return li;
  }));
}

async function refresh() {
  if (polling) return;
  polling = true;
  try {
    const response = await fetch('/api/bridge',{cache:'no-store',signal:AbortSignal.timeout(2500)});
    if (!response.ok) throw Error();
    draw(await response.json());
  } catch {
    draw({detail:'Bridge unavailable. Check the local mode service.'});
  } finally { polling = false; }
}
el('switch').onclick = () => {
  requested = current==='receive' ? 'ptp-shadow' : 'receive';
  const rx = requested==='receive';
  set('prompt','Switch to '+title(requested)+'?');
  set('effect','The M-HAT will restart. '+(rx ?
    'GPS labels will stop. The receiver will rejoin the local network before supplying PPS.' :
    'PPS will leave chrony before GPS timing starts. BLE will listen only.'));
  set('apply',rx ? 'Start receiver' : 'Prepare GM');
  set('error','');
  dialog.showModal();
};
el('cancel').onclick = () => dialog.close();
dialog.onclose = () => { el('key').value=''; };
el('choose').onsubmit = async event => {
  event.preventDefault();
  el('apply').disabled=true;
  try {
    if (!current || current===requested) throw Error();
    const res = await fetch('/api/bridge',{method:'POST',headers:{'Content-Type':'application/json'},
        body:JSON.stringify({mode:requested,token:el('key').value}),signal:AbortSignal.timeout(4500)});
    if (res.status!==202) throw Error();
    pendingUntil=Date.now()+30000;
    dialog.close();
    el('switch').disabled=true;
    set('headline','Changing direction');
    set('switch','Switching…');
  } catch {
    set('error','Switch unconfirmed. Check the live role, secure connection and operator key.');
  } finally {
    el('apply').disabled=false;
    el('key').value='';
  }
};
refresh();
setInterval(refresh,1000);
