// Copyright 2026 Jonathan Yantis. MIT.
'use strict';

const byId = id => document.getElementById(id);
const text = (id, value) => { byId(id).textContent = value; };
const integer = value => Math.round(value).toLocaleString();
const ns = value => Number.isFinite(value) ? `${integer(value)} ns` : 'Unavailable';
let latest = null;
let previousRequest = false;

function stage(name, good, state, detail) {
  byId(`stage-${name}`).classList.toggle('good', good);
  text(`${name}-state`, state);
  text(`${name}-detail`, detail);
}

function plot(id, key, rows) {
  const canvas = byId(id);
  const ctx = canvas.getContext('2d');
  const width = canvas.clientWidth;
  const height = canvas.clientHeight;
  if (!width || !height) return;
  const scale = window.devicePixelRatio || 1;
  canvas.width = width * scale;
  canvas.height = height * scale;
  ctx.scale(scale, scale);
  const points = rows.filter(row => Number.isFinite(row[key]));
  const caption = key === 'phase_ns' ? 'phase-caption' : 'phc-caption';
  if (!points.length) { text(caption, latest ? 'No observations in this window' : 'Live samples unavailable'); return; }
  const styles = getComputedStyle(document.documentElement);
  const max = Math.max(10, ...points.map(row => Math.abs(row[key])));
  const bound = Math.ceil(max / 10 ** Math.floor(Math.log10(max))) * 10 ** Math.floor(Math.log10(max));
  const left = Math.min(width * .32, Math.max(50, String(integer(bound)).length * 7 + 22));
  const right = width - 10;
  const top = 11;
  const bottom = height - 23;
  const end = rows.at(-1).boot_s;
  const seconds = Number(byId('window').value);
  const x = value => left + (value - end + seconds) / seconds * (right - left);
  const y = value => top + (bound - value) / (2 * bound) * (bottom - top);
  ctx.font = '11px system-ui';
  ctx.fillStyle = styles.getPropertyValue('--muted');
  ctx.strokeStyle = styles.getPropertyValue('--line');
  ctx.textAlign = 'right';
  ctx.textBaseline = 'middle';
  for (const value of [bound, 0, -bound]) {
    ctx.beginPath(); ctx.moveTo(left, y(value)); ctx.lineTo(right, y(value)); ctx.stroke();
    ctx.fillText(`${integer(value)} ns`, left - 6, y(value));
  }
  ctx.textAlign = 'left'; ctx.fillText(`−${seconds}s`, left, height - 9);
  ctx.textAlign = 'right'; ctx.fillText('Now', right, height - 9);
  ctx.strokeStyle = styles.getPropertyValue('--green');
  ctx.fillStyle = ctx.strokeStyle;
  ctx.lineWidth = 1.4;
  ctx.beginPath();
  let previous = null;
  for (const row of rows) {
    if (!Number.isFinite(row[key])) { previous = null; continue; }
    const value = row[key];
    if (previous && row.boot_s - previous.boot_s <= 2.5) ctx.lineTo(x(row.boot_s), y(value));
    else ctx.moveTo(x(row.boot_s), y(value));
    previous = row;
  }
  ctx.stroke();
  for (const row of points) ctx.fillRect(x(row.boot_s) - 1, y(row[key]) - 1, 2, 2);
  const rms = Math.sqrt(points.reduce((sum, row) => sum + row[key] ** 2, 0) / points.length);
  text(caption, `${points.length} observations · ${ns(rms)} RMS in this display window`);
}

function redraw() {
  if (!latest) return;
  const end = latest.rows.at(-1)?.boot_s;
  const rows = latest.rows.filter(row => end - row.boot_s <= Number(byId('window').value));
  const source = latest.current?.phc_source;
  plot('phase-chart', 'phase_ns', rows);
  plot('phc-chart', 'phc_ns', rows.map(row => source && row.phc_source === source ? row : {...row, phc_ns: null}));
}

function render(response) {
  latest = response;
  const d = response.current;
  if (!d) throw Error('No current observations');
  const gps = d.gps || {};
  const fix = gps.mode >= 2;
  const locked = d.pps_fresh && d.sources.GPPS?.selected && d.tracking.leap === 'Normal';
  const peer = d.bench_live;
  const delay = peer.peerMeanPathDelay ?? peer.meanPathDelay;
  text('headline', locked ? 'GPS PPS is disciplining the system clock.' : fix ? 'GPS fix acquired. Waiting for clock lock.' : 'Waiting for a GPS fix.');
  text('sample-time', `Updated ${new Date(d.t).toLocaleTimeString()}`);
  stage('gps', fix, gps.mode === 3 ? '3D fix' : fix ? '2D fix' : 'No current fix',
        Number.isFinite(gps.used) ? `${gps.used} satellites used${Number.isFinite(gps.visible) ? ` · ${gps.visible} visible` : ''}` : 'UART · satellite report unavailable');
  stage('pps', d.pps_fresh, d.pps_fresh ? 'Edges arriving' : 'No fresh edge',
        d.seq == null ? 'Kernel PPS unavailable' : `${integer(d.seq)} assertions`);
  stage('clock', locked, locked ? 'GPPS selected' : 'Awaiting discipline',
        locked ? `Stratum ${d.tracking.stratum} · chrony RMS ${ns(d.tracking.rms_ns)}` : d.gnss_reason || 'No current source');
  stage('eth', Boolean(d.ptp_serving || peer.peer_verified),
        peer.running ? peer.peer_verified ? 'Following test peer' : 'Peer test active' : d.ptp_serving ? 'PTP serving' : d.ethernet_link ? 'Link up · waiting' : d.ethernet_link === false ? 'Link down' : 'Link unknown',
        peer.running ? `L2/P2P · ${peer.role}` : d.ptp_serving ? 'L2/E2E · hardware timestamps' : d.ptp_reason || 'Hardware timestamp path');
  text('pps-value', d.pps_fresh ? `${ns(d.phase_ns)} latest IRQ phase` : 'No fresh edge');
  text('phc-value', Number.isFinite(d.phc_ns) ? `${ns(d.phc_ns)} · ${peer.peer_verified ? 'received PHC' : 'locally disciplined PHC'}` : 'No current PHC observation');
  text('ptp-role', peer.running ? `${peer.role} · ${peer.portState || 'acquiring'}` : d.ptp_serving ? 'Server · L2/E2E' : 'Waiting');
  text('tai', Number.isFinite(d.tai_s) ? `${d.tai_s} s` : 'Unavailable');
  text('bracket', ns(d.bracket_ns));
  text('coarse-age', d.sources.NMEA?.age_s != null ? `${d.sources.NMEA.age_s} s ago · reach ${d.sources.NMEA.reach}` : 'Unavailable');
  text('peer-offset', peer.peer_verified && peer.offsetFromMaster != null ? ns(Number(peer.offsetFromMaster)) : peer.role === 'server' ? 'Measured at receiver' : 'No synchronized peer');
  text('peer-delay', peer.delayMechanism === '2' && Number(delay) > 0 ? ns(Number(delay)) : 'Unavailable');
  text('last-test', d.bench_last.label || 'No peer measurement has been recorded.');
  redraw();
}

async function refresh() {
  if (previousRequest) return;
  previousRequest = true;
  try {
    const response = await fetch('/api/status', {signal: AbortSignal.timeout(5000)});
    if (!response.ok) throw Error('Status request failed');
    render(await response.json());
  } catch {
    latest = null;
    text('headline', 'Live samples unavailable. Retrying…');
    text('sample-time', 'Last observations are stale');
    for (const name of ['gps','pps','clock','eth']) stage(name, false, 'Stale', 'Waiting for a fresh sample');
    for (const id of ['pps-value','phc-value','ptp-role','tai','bracket','coarse-age','peer-offset','peer-delay']) text(id, 'Unavailable');
    plot('phase-chart', 'phase_ns', []);
    plot('phc-chart', 'phc_ns', []);
  } finally {
    previousRequest = false;
  }
}

byId('window').addEventListener('change', redraw);
new ResizeObserver(redraw).observe(byId('main'));
refresh();
setInterval(refresh, 2000);
