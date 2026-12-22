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
  init       --name "My network"
  show       Print the validated file
  add        --node ID --target t096 --name NAME [--role GM|RC]
  set        --node ID [--name NAME] [--role GM|RC] [--alias ALIAS]
  bind       --node ID --target BOARD --silicon 16HEX
  remove     --node ID  (local plan only, does not revoke credentials)
  rename     --name NAME
  timing     --dual on|off [--tx NODE]
  rotate-public  --revision N  (upgrade a preview plan, then reprovision each clock)
  import     --from FILE  (accept a newer descendant only)
  plan       --node ID  (offline, requires binding)
  check      Print group, revision and fingerprint
Optional add/set fields: --alias TEXT --battery installed|absent|unknown
                         --rotation clockwise|counterclockwise
                         --duty hot|usb|normal --rx on|off|default
Use --revision N to reject edits against a changed revision. No USB access.`;
const commands = {
  'rotate-public': '',
  init: 'name',
  timing: 'dual tx',
  show: '',
  add: 'node target name role alias battery rotation duty rx',
  set: 'node name role alias battery rotation duty rx',
  bind: 'node target silicon',
  remove: 'node',
  rename: 'name',
  import: 'from',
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
  const mutate = !['plan', 'show', 'check', 'projection'].includes(cmd);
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
    } else if (cmd === 'show') {
      console.log(JSON.stringify(m, null, 2));
      return;
    } else if (cmd === 'projection' || cmd === 'plan') {
      const projection = project(m, v.node);
      projection.lora = radioDefault(m, projection.node);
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
      const blocked = setupLimit(m, n);
      if (blocked) {
        console.log(JSON.stringify({ ...projection, blocked, hardwareChecked: false }));
        return;
      }
      const pages = records({
        ...setupOptions(m, n.id),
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
          if (!d.dual) delete d.tx;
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
