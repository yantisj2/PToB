// Copyright (c) 2026 Jonathan Yantis. MIT.
// Shared by the GitHub relay and the browser. Only signed data selects images.
import { pin } from './firmware-pin.mjs';
export const manifestName = 'ptob-manifest-v1.json';
export const signatureName = 'ptob-manifest-v1.sig';
export function firmwareFile(tag, board, version) {
  return (tag.startsWith('firmware-v1-') ? 'ptob-v1-' : 'ptob-') + board + '-' + version + '.bin';
}
export const tagPattern = /^firmware-[a-z0-9][a-z0-9.-]{0,68}$/;
const version = /^(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})\.(0|[1-9]\d{0,5})$/;
const digest = /^[a-f0-9]{64}$/;
const revision = /^[a-f0-9]{40}$/;
const layouts = {
  ht1: 'HT1_COMBINED',
  t096: 'T096_SPLIT',
  hv4: 'HV4_OTA_P1',
  w12: 'W12_FACTORY_P1',
  n30: 'N30_OTA_P1',
  corese: 'CORESE_FACTORY_P1',
  ss3: 'SS3_FACTORY_P1',
  twatch: 'TWATCH_OTA_P1',
};
function fields(record, names) {
  const allowed = new Set(names.split(' '));
  check(Object.keys(record).every((k) => allowed.has(k)));
}
function check(condition) {
  if (!condition) throw Error('Unverified firmware catalog.');
}
export function compareVersion(a, b) {
  const x = a.split('.').map(Number),
    y = b.split('.').map(Number);
  return x[0] - y[0] || x[1] - y[1] || x[2] - y[2];
}
export async function sha(bytes) {
  return Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256', bytes)), (v) =>
    v.toString(16).padStart(2, '0'),
  ).join('');
}
const decode = (text) => Uint8Array.from(atob(text), (c) => c.charCodeAt(0));
export async function verifyCatalog(envelope, trust = pin) {
  check(
    typeof envelope.manifest === 'string' &&
      envelope.manifest.length <= 87384 &&
      envelope.signature?.length === 88,
  );
  const bytes = decode(envelope.manifest),
    signature = decode(envelope.signature);
  const key = await crypto.subtle.importKey('spki', decode(trust.key), 'Ed25519', false, [
    'verify',
  ]);
  check(
    signature.length === 64 &&
      bytes.length <= 65536 &&
      (await crypto.subtle.verify('Ed25519', key, signature, bytes)),
  );
  const m = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes));
  fields(
    m,
    'format repository tag channel source_commit source_sha256 status release_approved protocol setup provisioning supported_upgrades supported_downgrades images radio_startup',
  );
  check(m.radio_startup === undefined || typeof m.radio_startup === 'boolean');
  const stable = m.channel === 'stable';
  const bootstrap = m.tag === trust.tag;
  check(
    m.format === 1 &&
      m.repository === 'yantisj2/PToB' &&
      tagPattern.test(m.tag) &&
      !m.tag.includes('..') &&
      (stable
        ? m.status === 'signed-release'
        : m.channel === 'prerelease' && m.status === 'signed-prerelease') &&
      m.protocol === '1.0' &&
      m.setup === 'P4' &&
      m.provisioning === 'P1' &&
      revision.test(m.source_commit) &&
      !m.private &&
      !m.mesh &&
      !m.devices &&
      !m.commissioning &&
      Array.isArray(m.images) &&
      m.images.length > 0 &&
      m.images.length <= Object.keys(layouts).length &&
      Array.isArray(m.supported_downgrades) &&
      !m.supported_downgrades.length &&
      Array.isArray(m.supported_upgrades) &&
      m.supported_upgrades.length <= 64,
  );
  const files = {
    [manifestName]: [bytes.length, await sha(bytes)],
    [signatureName]: [signature.length, await sha(signature)],
  };
  if (bootstrap)
    check(
      m.source_commit === trust.commit &&
        files[manifestName][1] === trust.files[manifestName][1] &&
        files[signatureName][1] === trust.files[signatureName][1],
    );
  else check(m.release_approved === true && digest.test(m.source_sha256));
  const boards = new Set();
  for (const row of m.images) {
    const b = row.board,
      nordic = b === 'ht1' || b === 't096';
    fields(
      row,
      'board layout chip version file sha256 size_bytes runtime_modes load_address application_end_exclusive erase_alignment install_allowed' +
        (nordic
          ? ''
          : ' slot configuration_address configuration_bytes preserve_partition_table full_erase_allowed required_partition_table_sha256 required_partition_sector_sha256 build_id setup_entry lora_rx rc9 estimated_relay fine_clock standard_ble'),
    );
    const large = ['ss3', 'corese', 'twatch'].includes(b);
    const primary = b === 'hv4' && row.standard_ble === false;
    const dual = (b === 'w12' || b === 'n30') && row.standard_ble === false;
    check(JSON.stringify(row.runtime_modes) === JSON.stringify(nordic || primary ? ['GM', 'RC'] : ['RC']));
    if (!nordic) {
      check(row.setup_entry === 'enter_setup' && typeof row.standard_ble === 'boolean' &&
        !(large && row.standard_ble) && row.fine_clock === (b !== 'ss3' && b !== 'twatch') &&
        row.estimated_relay === (primary || dual) && row.rc9 === (dual || b === 'twatch') &&
        row.lora_rx === (primary || dual || b === 'twatch') &&
        row.slot === (['n30','hv4','twatch'].includes(b) ? 'app0' : 'factory') &&
        row.configuration_address === ({n30:0x33a000,corese:0x70a000,ss3:0x53b000,twatch:0x40a000}[b] ?? 0x400000) &&
        row.configuration_bytes === 0x6000);
    }
    check(
      Object.hasOwn(layouts, b) &&
        !boards.has(b) &&
        row.layout === layouts[b] &&
        version.test(row.version) &&
        row.file === firmwareFile(m.tag, b, row.version) &&
        digest.test(row.sha256) &&
        Number.isSafeInteger(row.size_bytes) &&
        row.size_bytes >= 8 &&
        row.erase_alignment === 4096 &&
        row.load_address === (nordic ? 0x26000 : 0x10000) &&
        row.application_end_exclusive === (nordic ? (b === 'ht1' ? 0xd7000 : 0xd5000) : large ? 0x210000 : primary ? 0x150000 : 0x110000) &&
        row.load_address + Math.ceil(row.size_bytes / 4096) * 4096 <=
          row.application_end_exclusive &&
        row.chip === (nordic ? 'nRF52840' : 'ESP32-S3') &&
        typeof row.install_allowed === 'boolean' &&
        !row.silicon &&
        !row.unit &&
        !row.private &&
        !row.factory_mac &&
        !row.registry_sha256 &&
        Array.isArray(row.runtime_modes) &&
        row.runtime_modes.length &&
        row.runtime_modes.every((x) => ['GM', 'RC'].includes(x)),
    );
    if (!nordic)
      check(
        (!row.install_allowed || ['hv4', 'w12', 'n30'].includes(b)) &&
          row.preserve_partition_table === true &&
          row.full_erase_allowed === false &&
          digest.test(row.build_id) &&
          digest.test(row.required_partition_table_sha256) &&
          digest.test(row.required_partition_sector_sha256),
      );
    boards.add(b);
    files[row.file] = [row.size_bytes, row.sha256];
    const previous = Object.keys(trust.files).find(
      (k) => k.startsWith('ptob-' + b + '-') && k.endsWith('.bin'),
    );
    if (previous && !bootstrap)
      check(compareVersion(row.version, previous.slice(('ptob-' + b + '-').length, -4)) > 0);
  }
  const paths = new Set();
  for (const t of m.supported_upgrades) {
    if (t.transport === 'ESP-ROM') {
      fields(t, 'board commit source version transport readback retention size sha256 md5 recovery layout boot_sha256 alternate_boot_sha256 ota_sha256');
      const row = m.images.find((r) => r.board === t.board);
      const id = t.board + ':' + t.source;
      check(
        row?.chip === 'ESP32-S3' && row.install_allowed && m.release_approved === true &&
        !paths.has(id) && version.test(t.version) && compareVersion(t.version, row.version) < 0 &&
        revision.test(t.commit) && digest.test(t.source) && t.source !== row.build_id &&
        t.readback === 'app-and-tail' && t.retention === 'preserve' &&
        Number.isSafeInteger(t.size) && t.size >= 32 &&
        t.size <= row.application_end_exclusive - row.load_address &&
        digest.test(t.sha256) && t.sha256 !== row.sha256 && /^[a-f0-9]{32}$/.test(t.md5) &&
        tagPattern.test(t.recovery) && t.recovery !== m.tag &&
        t.layout === row.required_partition_sector_sha256 &&
        typeof t.boot_sha256 === 'string' && digest.test(t.boot_sha256) &&
        (t.alternate_boot_sha256 === undefined ||
          (row.board === 'w12' && row.slot === 'factory' &&
            typeof t.alternate_boot_sha256 === 'string' && digest.test(t.alternate_boot_sha256) &&
            t.alternate_boot_sha256 !== t.boot_sha256)) &&
        (row.slot === 'app0' ? digest.test(t.ota_sha256) : t.ota_sha256 === undefined),
      );
      paths.add(id);
      continue;
    }
    fields(
      t,
      'board commit source version transport readback return retention host loader size sha256 recovery radio_startup export_family',
    );
    check(
      (t.radio_startup === undefined || typeof t.radio_startup === 'boolean') &&
        (t.export_family === undefined || t.export_family === 0x239a0071),
    );
    const row = m.images.find((r) => r.board === t.board);
    const id = t.board + ':' + t.version + ':' + t.source;
    check(
      row?.chip === 'nRF52840' && row.install_allowed &&
        m.release_approved === true &&
        !t.type &&
        !t.unit &&
        !t.silicon &&
        !paths.has(id) &&
        version.test(t.version) &&
        compareVersion(t.version, row.version) < 0 &&
        revision.test(t.commit) &&
        digest.test(t.source) &&
        t.transport === 'UF2' &&
        t.readback === 'CURRENT.UF2' &&
        t.return === 'identical-app' &&
        t.retention === 'preserve' &&
        t.host === 1 &&
        digest.test(t.loader) &&
        digest.test(t.sha256) &&
        t.recovery === t.sha256 &&
        Number.isSafeInteger(t.size) &&
        t.size >= 8 &&
        t.size + row.load_address <= row.application_end_exclusive,
    );
    const prior = trust.files['ptob-' + t.board + '-' + t.version + '.bin'];
    if (prior)
      check(
        t.commit === trust.commit &&
          t.size === prior[0] &&
          t.sha256 === prior[1] &&
          (!trust.source || t.source === trust.source),
      );
    paths.add(id);
  }
  for (const row of m.images)
    check(row.install_allowed === m.supported_upgrades.some((t) => t.board === row.board));
  return { manifest: m, files };
}

// A stable release takes precedence over a prerelease for the same board.
// Never silently choose between two different images claiming one version.
export function selectReleases(catalogs) {
  const choices = new Map(),
    conflicts = new Set();
  for (const { manifest: m, files } of catalogs) {
    for (const row of m.images) {
      const b = row.board,
        old = choices.get(b);
      const order = old
        ? Number(m.channel === 'stable') - Number(old.manifest.channel === 'stable') ||
          compareVersion(row.version, old.row.version)
        : 1;
      if (order < 0) continue;
      if (order === 0 && row.sha256 !== old.row.sha256) {
        conflicts.add(b);
        continue;
      }
      if (order === 0 && m.tag <= old.manifest.tag) continue;
      if (order > 0) conflicts.delete(b);
      choices.set(b, { manifest: m, row, files });
    }
  }
  for (const b of conflicts) choices.delete(b);
  return choices;
}
