// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import {records, identify, provisionBlank, replaceT096, replaceESP} from './browser.mjs'
import {createPlan, setupOptions} from './mesh.mjs'
import assert from 'node:assert/strict'
import {readFile} from 'node:fs/promises'
// Exercise the mesh-to-enrollment path, including a return to legacy LR.
for (const target of ['ht1', 't096']) {
  const silicon = '0000000000000001'
  const mesh = createPlan('Bench', [{id:'gm', target, name:'Roof', role:'GM', silicon}])
  mesh.dual = true
  mesh.tx = 'gm'
  for (const [profile, code] of [[undefined, 0], ['lr', 0], ['mr', 9], ['sr', 10], ['hf', 11], ['lr', 0]]) {
    if (profile) mesh.loraProfile = profile
    const {E} = records({...setupOptions(mesh, 'gm'), target, silicon,
      generation:1n, mapGeneration:1n, prefsGeneration:1n})
    assert.equal(E[43], 2)
    assert.equal(E[101], code)
  }
}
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
for (const target of ['hv4','w12','n30','ss3','corese','twatch']) {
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

for (const target of ['n30','w12','hv4','ss3','corese','twatch']) {
  const b = {...binding,target,runtime_modes:target==='hv4'?['GM','RC']:['RC']}
  const expected = {...checked,prefsGeneration:7n}
  const state = {...active,target,prefs_generation:7,prefs_state:3}
  const settings = {...options,battery:0,rotation:Number(target==='n30'),role:target==='hv4'?'GM':'RC'}
  const pages = records({...settings,...b,generation:2n,mapGeneration:2n,prefsGeneration:8n})
  let current, data
  const exchange = async line => {
    if (line === 'identify\n') return JSON.stringify(state)+'\n'
    const raw = Buffer.from(line.slice(2,-1),'hex')
    const op = String.fromCharCode(raw[18])
    const body = raw.subarray(20,-4)
    let reply = 'OK'
    if (op === 'B') reply='REBOOT'
    else if (op === 'W') data.push(body)
    else if (op === 'K') {
      assert.equal(body.toString(),current)
      assert.equal(Buffer.concat(data).toString('hex'),hex(pages[current]))
      if (current==='E') {
        state.generation++; state.map_state=4
        if (target==='n30') state.prefs_state=4
      } else if (current==='M') { state.map_state=3; state.map_generation++ }
      else { state.prefs_state=3; state.prefs_generation++ }
      reply='SAVED'
    } else {
      current=op; data=[]
      assert.equal(body.readBigUInt64LE(),op==='P'?7n:1n)
    }
    return 'P4 '+(++state.next)+' '+reply+'\n'
  }
  if (target==='n30') await assert.rejects(replaceESP(exchange,b,settings,{...expected,prefsGeneration:6n}))
  await replaceESP(exchange,b,settings,expected)
  assert.equal(state.map_generation,2)
  if (target==='n30') assert.equal(state.prefs_generation,8)
}
