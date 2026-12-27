// Copyright (c) 2026 Jonathan Yantis. MIT. Offline only.
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { createPlan, parsePlan, recordOptions, setupOptions, supportsProfile } from './mesh.mjs';
import { records } from './browser.mjs';

const cases = JSON.parse(execFileSync(process.env.PYTHON || 'python3.11',
  ['-B', fileURLToPath(new URL('mesh_vectors.py', import.meta.url))]));
assert.equal(cases.length, 88);
for (const {plan, choice, pages} of cases) {
  const mesh = parsePlan(JSON.stringify({...createPlan('Contract'), ...plan}));
  const {id, target, silicon} = mesh.nodes[0];
  const nordic = ['ht1', 't096'].includes(target);
  const options = nordic ? setupOptions(mesh, id) : recordOptions(mesh, id);
  const actual = records({
    ...options, target, silicon,
    runtime_modes: target === 'hv4' ? ['GM', 'RC'] : ['RC'],
    generation: 2n**54n + 1n, mapGeneration: 2n**54n + 3n, prefsGeneration: 2n**54n + 5n,
  });
  const digest = (bytes) => createHash('sha256').update(bytes).digest('hex');
  assert.deepEqual(Object.fromEntries(Object.entries(actual).map(([k,v]) => [k,digest(v)])), pages,
    target + ' ' + options.role + ' ' + choice);
}
for (const [board, before, now] of [
  ['ht1','0.15.518','0.15.544'], ['t096','0.15.518','0.15.544'],
  ['w12','0.2.78','0.2.88'], ['n30','0.2.102','0.2.105'],
  ['twatch','0.1.61','0.1.68'], ['hv4','0.1.11','0.1.19'],
]) {
  assert(!supportsProfile(board, before, 'lr'));
  assert(supportsProfile(board, before, 'hf'));
  assert(supportsProfile(board, now, 'lr'));
  assert(!supportsProfile(board, now, 'unknown'));
  assert(!supportsProfile(board, now + '-test', 'lr'));
}
console.log(cases.length + ' plans match independent firmware P1 records and profile gates');
