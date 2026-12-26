// Copyright (c) 2026 Jonathan Yantis. MIT. Local file edits only.
import { parseArgs } from 'node:util';
import {
  readFileSync,
  openSync,
  closeSync,
  writeFileSync,
  fsyncSync,
  renameSync,
  unlinkSync,
  lstatSync,
} from 'node:fs';
import { resolve } from 'node:path';
import {
  PUBLIC,
  targets,
  publicProfile,
  rotatePublic,
  createPlan,
  parsePlan,
  change,
  accept,
  project,
  digest,
  setupLimit,
  setupOptions,
  radioDefault,
} from './mesh.mjs';
import { records } from './browser.mjs';
const usage = `ptobctl mesh COMMAND FILE [options]
Targets: ${targets.join(', ')}
  init       --name "My network"
  show       Print the validated file
  add        --node ID --target t096 --name NAME [--role GM|RC]
  set        --node ID [--name NAME] [--role GM|RC] [--alias ALIAS]
  bind       --node ID --target BOARD --silicon 16HEX
  remove     --node ID  (local plan only, does not revoke credentials)
  rename     --name NAME
  timing     --dual on|off [--tx NODE] [--lora-profile lr|mr|sr|hf]
  rotate-public  --revision N  (upgrade a preview plan, then reprovision each clock)
  import     --from FILE  (accept a newer descendant only)
  registry   --revision N [--metadata REGISTRY]  (bound device names)
  names      --from FILE  (compare against an earlier mesh backup)
  plan       --node ID  (offline, requires binding)
  check      Print group, revision and fingerprint
Optional add/set fields: --alias TEXT --battery installed|absent|unknown
                         --rotation clockwise|counterclockwise
                         --duty hot|usb|normal --rx on|off|default
Use --revision N to reject edits against a changed revision. No USB access.`;
const commands = {
  'rotate-public': '',
  init: 'name',
  timing: 'dual tx lora-profile',
  show: '',
  add: 'node target name role alias battery rotation duty rx',
  set: 'node name role alias battery rotation duty rx',
  bind: 'node target silicon',
  remove: 'node',
  rename: 'name',
  import: 'from',
  registry: '',
  names: 'from',
  plan: 'node',
  check: '',
  projection: 'node',
};
const check = (value, why) => {
  if (!value) throw Error(why);
};
function read(path) {
  const st = lstatSync(path);
  check(st.isFile() && st.size <= 524288, 'Expected a regular JSON file up to 512 KiB.');
  return parsePlan(new TextDecoder('utf-8', { fatal: true }).decode(readFileSync(path)));
}
function write(path, m) {
  const tmp = path + '.' + crypto.randomUUID() + '.tmp';
  const fd = openSync(tmp, 'wx', 0o600);
  try {
    try {
      writeFileSync(fd, JSON.stringify(m, null, 2) + '\n');
      fsyncSync(fd);
    } finally {
      closeSync(fd);
    }
    renameSync(tmp, path);
  } catch (e) {
    try {
      unlinkSync(tmp);
    } catch {}
    throw e;
  }
}
function registry(plan) {
  const entries = plan.nodes
    .filter((n) => n.silicon)
    .map((n) => [n.silicon, { alias: n.alias ?? n.name, target: n.target }])
    .sort(([a], [b]) => a.localeCompare(b));
  check(entries.length > 0 && entries.length <= 128, 'Expected 1–128 bound devices.');
  return { schema: 1, devices: Object.fromEntries(entries) };
}
async function compareNames(previous, plan) {
  await accept(previous, plan);
  const before = previous.nodes.some((n) => n.silicon) ? registry(previous).devices : {};
  const after = registry(plan).devices;
  const added = [],
    removed = [],
    renamed = [],
    review = [];
  for (const [id, entry] of Object.entries(after)) {
    const old = before[id];
    if (!old) added.push(entry.alias);
    else {
      check(old.target === entry.target, 'Factory ID changed board family.');
      if (old.alias !== entry.alias) renamed.push({ from: old.alias, to: entry.alias });
    }
  }
  for (const [id, entry] of Object.entries(before)) if (!after[id]) removed.push(entry.alias);
  if (added.length || removed.length || renamed.length) {
    for (const node of plan.nodes) {
      if (!node.silicon || !before[node.silicon]) continue;
      const method =
        node.target === 't096' ? 'map' : node.target === 'ht1' ? 'enrollment' : 'esp-setup';
      review.push({ node: node.id, name: node.name, target: node.target, method });
    }
  }
  return {
    from: previous.revision,
    revision: plan.revision,
    fingerprint: await digest(plan),
    hardwareChecked: false,
    added,
    removed,
    renamed,
    review,
  };
}
async function run() {
  const [cmd, file, ...args] = process.argv.slice(2);
  if (!cmd || cmd === '--help' || cmd === '-h') {
    console.log(usage);
    return;
  }
  check(Object.hasOwn(commands, cmd) && file && !file.startsWith('-'), usage);
  const opts = commands[cmd].split(' ').filter(Boolean).concat('revision');
  const { values: v } = parseArgs({
    args,
    options: Object.fromEntries(opts.map((k) => [k, { type: 'string' }])),
  });
  check(
    new Set(args.filter((x) => x.startsWith('--')).map((x) => x.split('=')[0])).size ===
      args.filter((x) => x.startsWith('--')).length,
    'Duplicate option.',
  );
  const path = resolve(file);
  const mutate = !['plan', 'show', 'check', 'projection', 'registry', 'names'].includes(cmd);
  const lock = path + '.lock';
  const fd = mutate ? openSync(lock, 'wx', 0o600) : null;
  try {
    let m;
    try {
      m = read(path);
    } catch (e) {
      if (e.code !== 'ENOENT' || !['init', 'import'].includes(cmd)) throw e;
    }
    if (v.revision !== undefined)
      check(
        String(m?.revision ?? 0) === v.revision,
        'Revision changed. Read the latest file first.',
      );
    if (cmd === 'init') {
      check(!m, 'File already exists.');
      m = createPlan(v.name);
    } else if (cmd === 'import') m = await accept(m, read(resolve(v.from)));
    else if (cmd === 'rotate-public') {
      check(v.revision, 'Review the file first and pass --revision N.');
      m = await rotatePublic(m);
    } else if (cmd === 'registry' || cmd === 'names') {
      check(cmd !== 'names' || v.from, 'Choose the earlier backup with --from.');
      const result =
        cmd === 'registry' ? registry(m) : await compareNames(read(resolve(v.from)), m);
      console.log(JSON.stringify(result, null, 2));
      return;
    } else if (cmd === 'show') {
      console.log(JSON.stringify(m, null, 2));
      return;
    } else if (cmd === 'projection' || cmd === 'plan') {
      const projection = project(m, v.node);
      projection.lora = radioDefault(m, projection.node);
      if (['t096','ht1','hv4','n30','w12','twatch'].includes(projection.node.target))
        projection.loraProfile = m.loraProfile ?? 'lr';
      if (cmd === 'projection') {
        setupOptions(m, v.node);
        check(v.revision, 'Choose the expected --revision.');
        console.log(
          JSON.stringify({
            ...projection,
            group: PUBLIC.group,
            epoch: publicProfile(m).epoch,
            key: PUBLIC.key,
          }),
        );
        return;
      }
      const n = projection.node;
      // ESP32 plan previews describe required build capabilities. They never
      // grant installation rights or relax the USB projection checks above.
      const esp = !['t096', 'ht1'].includes(n.target);
      const blocked = esp && !n.duty ? '' : setupLimit(m, n);
      if (blocked) {
        console.log(JSON.stringify({ ...projection, blocked, hardwareChecked: false }));
        return;
      }
      if (esp) {
        projection.lora = ['ss3', 'corese'].includes(n.target)
          ? 'unavailable'
          : m.dual === false || n.rx === false
            ? 'off'
            : 'rx';
        projection.requires = { role: n.role, lora: projection.lora };
        if (n.role === 'GM') projection.requires.reference = 'GNSS and PPS';
      }
      const options = esp
        ? {
            name: n.name,
            role: n.role,
            lora: ['default', 'rx', 'tx', 'off'].indexOf(radioDefault(m, n)),
            loraProfile: radioDefault(m, n) === 'tx' ? projection.loraProfile : 'lr',
            runtime_modes: n.role === 'GM' ? ['GM', 'RC'] : ['RC'],
            group: PUBLIC.group,
            epoch: PUBLIC.epoch,
            key: Uint8Array.from(atob(PUBLIC.key), (c) => c.charCodeAt(0)),
            names: new Map(Object.entries(projection.names)),
            rotation: n.screenRotation === 'counterclockwise' ? 1 : 0,
          }
        : setupOptions(m, n.id);
      const pages = records({
        ...options,
        silicon: n.silicon,
        target: n.target,
        generation: 1n,
        mapGeneration: 1n,
        prefsGeneration: 1n,
      });
      console.log(
        JSON.stringify(
          {
            ...projection,
            group: PUBLIC.group,
            epoch: publicProfile(m).epoch,
            blankBankBytes: Object.fromEntries(
              Object.entries(pages).map(([k, v]) => [k, v.length]),
            ),
            hardwareChecked: false,
          },
          null,
          2,
        ),
      );
      return;
    } else if (cmd !== 'check')
      m = await change(m, (d) => {
        if (cmd === 'timing') {
          check(
            ['on', 'off'].includes(v.dual) && (!v.tx || v.dual === 'on'),
            'Choose --dual on or off. Only dual timing can have a transmitter.',
          );
          d.dual = v.dual === 'on';
          if (v.tx) d.tx = v.tx;
          if (v['lora-profile'] !== undefined) {
            check(d.dual, 'Enable dual timing to select a LoRa profile.');
            d.loraProfile = v['lora-profile'];
          }
          if (!d.dual) { delete d.tx; delete d.loraProfile; }
          return;
        }
        if (cmd === 'rename') {
          d.name = v.name;
          return;
        }
        let n = d.nodes.find((x) => x.id === v.node);
        if (cmd === 'add') {
          check(!n, 'Node ID already exists.');
          n = { id: v.node, target: v.target, name: v.name, role: v.role ?? 'RC' };
          d.nodes.push(n);
        } else check(n, 'Unknown node ID.');
        if (cmd === 'remove') {
          d.nodes.splice(d.nodes.indexOf(n), 1);
          return;
        }
        if (cmd === 'bind') {
          check(
            n.target === v.target && v.silicon && (!n.silicon || n.silicon === v.silicon),
            'Check target and factory binding.',
          );
          n.silicon = v.silicon;
          return;
        }
        for (const k of ['name', 'role', 'alias']) if (v[k] !== undefined) n[k] = v[k];
        if (v.duty !== undefined) {
          if (v.duty === 'normal') delete n.duty;
          else n.duty = v.duty;
        }
        if (v.rx !== undefined) {
          check(['on', 'off', 'default'].includes(v.rx), 'Choose --rx on, off or default.');
          if (v.rx === 'default') delete n.rx;
          else n.rx = v.rx === 'on';
        }
        if (v.rotation !== undefined) n.screenRotation = v.rotation;
        if (v.battery !== undefined) {
          check(
            n.target === 't096' && ['installed', 'absent', 'unknown'].includes(v.battery),
            'Invalid battery option.',
          );
          if (v.battery === 'unknown') delete n.batteryInstalled;
          else n.batteryInstalled = v.battery === 'installed';
        }
      });
    const fingerprint = await digest(m);
    if (mutate) write(path, m);
    console.log(
      JSON.stringify({
        name: m.name,
        id: m.id,
        revision: m.revision,
        nodes: m.nodes.length,
        bound: m.nodes.filter((n) => n.silicon).length,
        profile: publicProfile(m).profile,
        group: PUBLIC.group,
        epoch: publicProfile(m).epoch,
        fingerprint,
      }),
    );
  } finally {
    if (fd !== null) {
      closeSync(fd);
      unlinkSync(lock);
    }
  }
}
run().catch((e) => {
  console.error(e.code ?? e.message);
  process.exitCode = 1;
});
