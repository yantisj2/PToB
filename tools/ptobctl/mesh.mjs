// Portable public mesh plan. Copyright (c) 2026 Jonathan Yantis. MIT.
// No port access. The id and revision describe the file, never a radio mesh.
export const PREVIEW = Object.freeze({
  profile: 'ptob-public-v1',
  group: '254f0edf987d14b9',
  epoch: 1,
  key: 'vrUV3tQpPL5qs1bce0P0gDAQkTkDgfBdR7rsJAlkADU=',
});
// Intentionally public G1 interoperability material. No release signing authority.
export const PUBLIC = Object.freeze({
  profile: 'ptob-public-1.0-rc1',
  group: PREVIEW.group,
  epoch: 2,
  key: 'aSYS7TdjKCFmTFP8PAXwRMmmqpb/dAzplQhZTuJiGvw=',
});
export function publicProfile(plan) {
  if (plan.keyProfile === PREVIEW.profile) return PREVIEW;
  check(plan.keyProfile === PUBLIC.profile, 'Unknown public key profile.');
  return PUBLIC;
}
export function rotatePublic(plan) {
  check(publicProfile(plan) === PREVIEW, 'Already using the current public key.');
  return change(plan, (d) => {
    d.keyProfile = PUBLIC.profile;
  });
}
export const targets = ['t096', 'ht1', 'hv4', 'w12', 'n30', 'ss3', 'corese', 'twatch'];
const encoder = new TextEncoder();
const hex = (data) =>
  Array.from(new Uint8Array(data), (x) => x.toString(16).padStart(2, '0')).join('');
function check(value, reason) {
  if (!value) throw Error(reason);
}
function fields(obj, allowed) {
  check(
    obj &&
      Object.getPrototypeOf(obj) === Object.prototype &&
      Object.keys(obj).every((key) => allowed.includes(key)),
    'Unexpected or unsupported fields.',
  );
}
function visible(name, limit) {
  return (
    typeof name === 'string' &&
    name.trim() === name &&
    name.length &&
    !/[\x00-\x1f\x7f-\x9f\u2028-\u202e\u2066-\u2069\ud800-\udfff]/u.test(name) &&
    encoder.encode(name).length <= limit
  );
}
export function validate(m) {
  fields(m, [
    'schema',
    'id',
    'revision',
    'history',
    'name',
    'keyProfile',
    'profile',
    'nodes',
    'dual',
    'loraProfile',
    'tx',
  ]);
  check(
    m.schema === 'ptob.mesh/v1' &&
      m.profile === 'standard-ble-1.0' &&
      [PUBLIC.profile, PREVIEW.profile].includes(m.keyProfile),
    'Use a public PToB v1 plan. Private backups and simulation files are separate.',
  );
  check(
    visible(m.name, 96) &&
      typeof m.id === 'string' &&
      /^[a-f0-9]{8}-(?:[a-f0-9]{4}-){3}[a-f0-9]{12}$/.test(m.id),
    'Invalid mesh name or file ID.',
  );
  check(
    Array.isArray(m.history) &&
      m.revision === m.history.length + 1 &&
      m.revision <= 4096 &&
      m.history.every((x) => typeof x === 'string' && /^[a-f0-9]{64}$/.test(x)),
    'Invalid revision history.',
  );
  check(Array.isArray(m.nodes) && m.nodes.length <= 128, 'Use up to 128 nodes.');
  const ids = new Set(),
    devices = new Set(),
    aliases = new Set();
  for (const n of m.nodes) {
    fields(n, [
      'id',
      'name',
      'alias',
      'target',
      'role',
      'silicon',
      'batteryInstalled',
      'screenRotation',
      'duty',
      'rx',
    ]);
    check(
      typeof n.id === 'string' && /^[a-z0-9][a-z0-9_-]{0,31}$/.test(n.id) && !ids.has(n.id),
      'Choose a unique lowercase node ID.',
    );
    ids.add(n.id);
    check(
      targets.includes(n.target) &&
        (n.role === 'RC' || (n.role === 'GM' && ['ht1', 't096', 'hv4'].includes(n.target))),
      'Choose RC, or GM on T096, HT1 or GNSS-equipped HTV4.',
    );
    check(
      !('duty' in n) ||
        (n.duty === 'hot' && n.role === 'GM') ||
        (n.duty === 'usb' && n.role === 'RC' && ['ht1', 't096'].includes(n.target)),
      'Check the standby or USB role.',
    );
    check(
      !('rx' in n) || (typeof n.rx === 'boolean' && (!n.rx || !['ss3', 'corese'].includes(n.target))),
      'Check LoRa reception.',
    );
    check(visible(n.name, 24), 'Device names must fit 24 UTF-8 bytes.');
    const alias = n.alias ?? n.name;
    check(
      n.alias !== null &&
        typeof alias === 'string' &&
        alias.trim() === alias &&
        /^[a-zA-Z0-9 _.-]{1,24}$/.test(alias) &&
        !aliases.has(alias.toLowerCase()),
      'Give each node a unique ASCII alias of 1–24 characters.',
    );
    aliases.add(alias.toLowerCase());
    if ('silicon' in n) {
      check(
        typeof n.silicon === 'string' &&
          /^(?!0{16}$)[a-f0-9]{16}$/.test(n.silicon) &&
          !devices.has(n.silicon),
        'Factory IDs must be unique nonzero 16-digit lowercase hex strings.',
      );
      devices.add(n.silicon);
    }
    check(
      !('batteryInstalled' in n) ||
        (n.target === 't096' && typeof n.batteryInstalled === 'boolean'),
      'Battery setting requires T096.',
    );
    check(
      !('screenRotation' in n) ||
        (n.target === 'n30' && ['clockwise', 'counterclockwise'].includes(n.screenRotation)),
      'Rotation requires N30.',
    );
  }
  if ('loraProfile' in m) {
    check(m.dual && ['lr', 'mr', 'sr', 'hf'].includes(m.loraProfile), 'Choose LR, MR, SR or HF with dual timing.');
  }
  check(!('dual' in m) || typeof m.dual === 'boolean', 'Check dual timing.');
  check(
    !('tx' in m) ||
      (m.dual &&
        m.nodes.some(
          (n) => n.id === m.tx && n.role === 'GM' && ['ht1', 't096'].includes(n.target),
        )),
    'Choose one LoRa transmitter.',
  );
  return m;
}
export function parsePlan(text) {
  check(
    typeof text === 'string' && encoder.encode(text).length <= 524288,
    'Plan file exceeds 512 KiB.',
  );
  let m,
    count = 0;
  try {
    m = JSON.parse(text, (_, v) => {
      if (v && !Array.isArray(v) && typeof v === 'object') count += Object.keys(v).length;
      return v;
    });
  } catch {
    throw Error('Invalid mesh JSON.');
  }
  const separators = text.replace(/"(?:[^"\\]|\\.)*"/g, '').split(':').length - 1;
  check(count === separators, 'Duplicate JSON fields.');
  return validate(m);
}
export function createPlan(name, nodes = []) {
  return validate({
    schema: 'ptob.mesh/v1',
    id: crypto.randomUUID(),
    revision: 1,
    history: [],
    name,
    keyProfile: PUBLIC.profile,
    profile: 'standard-ble-1.0',
    nodes,
  });
}
export async function digest(m) {
  const text = JSON.stringify(validate(m), (_, v) =>
    v && !Array.isArray(v) && typeof v === 'object'
      ? Object.fromEntries(
          Object.keys(v)
            .sort()
            .map((k) => [k, v[k]]),
        )
      : v,
  );
  return hex(await crypto.subtle.digest('SHA-256', encoder.encode(text)));
}
export async function change(m, edit) {
  const draft = structuredClone(validate(m));
  edit(draft);
  const before = await digest(m);
  if ((await digest(draft)) === before) return m;
  draft.history.push(before);
  draft.revision++;
  return validate(draft);
}
export async function accept(current, incoming) {
  validate(incoming);
  if (!current) return incoming;
  const hash = await digest(current);
  if (hash === (await digest(incoming))) return current;
  check(
    publicProfile(incoming).epoch >= publicProfile(current).epoch &&
      incoming.id === current.id &&
      incoming.revision > current.revision &&
      incoming.history[current.revision - 1] === hash,
    'Different, stale or conflicting plan. Keep both files and reconcile edits.',
  );
  for (const n of current.nodes) {
    const next = incoming.nodes.find((x) => x.id === n.id);
    check(
      !n.silicon || !next || (next.silicon === n.silicon && next.target === n.target),
      'Cannot replace a factory binding in place.',
    );
  }
  return incoming;
}
export function project(m, id) {
  check(publicProfile(m) === PUBLIC, 'Rotate the preview key before provisioning.');
  const node = validate(m).nodes.find((n) => n.id === id);
  check(node?.silicon, 'Choose a node bound to a verified factory ID.');
  const names = Object.fromEntries(
    m.nodes.filter((n) => n.silicon).map((n) => [n.silicon, n.alias ?? n.name]),
  );
  return { node, names, revision: m.revision };
}
// Air compatibility is independent of the P1 startup byte. Only use these
// thresholds after matching a reviewed build, never to admit one by version.
const firstProfile = {
  t096: [15, 509, 511, 524],
  ht1: [15, 509, 511, 524],
  w12: [2, 77, 78, 79],
  n30: [2, 101, 102, 103],
  hv4: [1, 10, 11, 14],
  twatch: [1, 60, 61, 62],
};
export function minimumProfileVersion(board, profile) {
  if (!Object.hasOwn(firstProfile, board) || !['lr','mr','sr','hf'].includes(profile)) return;
  const [minor, auto, hf, lr] = firstProfile[board];
  return [0, minor, profile === 'lr' ? lr : profile === 'hf' ? hf : auto];
}
export function supportsProfile(board, version, profile) {
  const minimum = minimumProfileVersion(board, profile);
  if (!minimum || typeof version !== 'string' || !/^(?:0|[1-9]\d{0,5})(?:\.(?:0|[1-9]\d{0,5})){2}$/.test(version)) return false;
  const parts = version.split('.').map(Number);
  for (const [i, part] of parts.entries()) {
    if (part !== minimum[i]) return part > minimum[i];
  }
  return true;
}
export function radioDefault(m, node) {
  if (!['t096', 'ht1', 'hv4', 'n30', 'w12', 'twatch'].includes(node.target)) return 'default';
  if (m.dual && m.tx === node.id) return 'tx';
  if (m.dual === false || node.rx === false) return 'off';
  return m.dual ? 'rx' : 'default';
}
export function setupLimit(m, node) {
  if (node.target === 'hv4' && node.role === 'GM')
    return 'HTV4 needs a GM-capable release. Broadcasting as grandmaster requires GNSS and PPS.';
  if (['ss3', 'corese', 'twatch'].includes(node.target))
    return 'Connect a clock running a supported release to apply settings and names.';
  if (node.duty || ((m.dual || node.rx === false) && !['t096', 'ht1'].includes(node.target)))
    return 'This plan includes settings outside USB setup. Keep the backup and use the matching board tools.';
  return '';
}
// This projects saved intent only. Each transport must still check target,
// signed capabilities and the connected device before sending any bytes.
export function recordOptions(m, id) {
  const { node, names } = project(m, id);
  const radio = radioDefault(m, node);
  return {
    name: node.name,
    role: node.role,
    group: PUBLIC.group,
    epoch: PUBLIC.epoch,
    key: Uint8Array.from(atob(PUBLIC.key), (c) => c.charCodeAt(0)),
    names: new Map(Object.entries(names)),
    // Only the transmitter stores a startup choice. Zero leaves RX on automatic discovery.
    loraProfile: radio === 'tx' ? m.loraProfile ?? 'lr' : 'lr',
    lora: ['default', 'rx', 'tx', 'off'].indexOf(radio),
    battery: node.batteryInstalled === undefined ? 0 : node.batteryInstalled ? 2 : 1,
    rotation: node.screenRotation === 'counterclockwise' ? 1 : 0,
  };
}

export function setupOptions(m, id) {
  const { node } = project(m, id);
  const reason = setupLimit(m, node);
  check(!reason, reason);
  return recordOptions(m, id);
}
