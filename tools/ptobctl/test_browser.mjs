// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import {records, identify, provisionBlank, replaceT096} from './browser.mjs'
import assert from 'node:assert/strict'
import {readFile} from 'node:fs/promises'
const v = JSON.parse(await readFile(new URL('../../firmware/common/provisioning/web_p4.json',import.meta.url)))
const binding = {target:v.target, silicon:v.silicon, source:'test-source'}
const options = {...binding, generation:1n, mapGeneration:1n, group:v.group, epoch:v.epoch,
  key:Uint8Array.from(v.psk_hex.match(/../g), b=>parseInt(b,16)), name:'Café', battery:2,
  names:new Map(Object.entries(v.names))}
const hex = bytes => Array.from(bytes, b=>b.toString(16).padStart(2,'0')).join('')
const {E,M} = records(options)
assert.equal(hex(E),v.records.enroll)
assert.equal(hex(M),v.records.map)
const high = identify(v.large_counter.reply,binding)
assert.equal(high.generation, BigInt(v.large_counter.expected))
assert.equal(hex(records({...options,generation:high.generation+1n}).E),v.large_counter.enrollment)
const full = records({...options,names:new Map(Object.entries(v.limits.maximum.names))})
assert.equal(hex(new Uint8Array(await crypto.subtle.digest('SHA-256',full.M))), v.limits.maximum.sha256)
function replay(steps) {
  return async (line,timeout) => {
    const step=steps.shift()
    assert.equal(step.request,line)
    assert.ok(timeout>0 && timeout<=3000)
    return step.reply
  }
}
const steps = v.provision.slice()
const result = await provisionBlank(replay(steps),binding,options)
assert.equal(steps.length,1)
const after = identify(steps[0].reply,binding)
assert.ok(result.needsReconnect && after.boot!==result.previousBoot && after.map_generation===1n)
for (const sample of Object.values(v.interrupted)) {
  const run = sample.slice()
  await assert.rejects(provisionBlank(replay(run),binding,options))
  assert.equal(run.length,1)
}
for (const target of ['hv4','w12','n30']) {
  assert.throws(()=>records({...options,target,battery:0,role:'GM',prefsGeneration:1n}))
}
for (const field of ['target','silicon','source']) {
  assert.throws(()=>identify(v.provision[0].reply,{...binding,[field]:'other'}))
}
await assert.rejects(provisionBlank(replay(steps.slice()),binding,options))
console.log('Browser P4 vectors and interrupted commits passed')
const initial = v.provision[0].reply
assert.throws(()=>identify(initial.replace('{','{"storage":3,'),binding))
assert.throws(()=>identify(initial.replace('"generation":0','"generation":18446744073709551616'),binding))
for (const state of [0,2,3,4,5]) {
  let exchanges = 0
  await assert.rejects(provisionBlank(async () => {
    exchanges++
    return initial.replace('"storage":1','"storage":'+state)
  }, binding,options))
  assert.equal(exchanges,1)
}

const active = JSON.parse(steps[0].reply)
const checked = {boot:active.boot, next:active.next, generation:1n, mapGeneration:1n}
for (const diff of [{generation:2},{map_generation:2},{storage:2},{map_state:4},
                    {next:active.next+1},{boot:'1234567890abcdef'}]) {
  const sent = []
  await assert.rejects(replaceT096(async line => {
    sent.push(line)
    return JSON.stringify({...active,...diff})+'\n'
  },binding,options,checked))
  assert.deepEqual(sent,['identify\n'])
}
console.log('Replacement rejects changed boots, sequences, generations and unsafe banks')
