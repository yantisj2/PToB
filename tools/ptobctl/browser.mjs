// P1 records and P4 setup transport. No port selection, storage or installer.
// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
const ids = new Map(['t096','hv4','n30','w12','ht1','ss3','corese','twatch'].map((name, i) => [name, i+1]))
const enc = new TextEncoder()
const max = (1n << 64n) - 1n
const view = bytes => new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength)
function require(ok) {
  if (!ok) throw new Error('Invalid or unsupported PToB setup state')
}
function id(hex) {
  require(typeof hex === 'string' && /^[0-9a-f]{16}$/.test(hex) && BigInt('0x'+hex) > 0n)
  return BigInt('0x'+hex)
}
export function crc(bytes) {
  let c = -1
  for (const byte of bytes) {
    c ^= byte
    for (let i=0; i<8; i++) c = (c >>> 1) ^ ((c & 1) ? 0xedb88320 : 0)
  }
  return ~c >>> 0
}
function header(magic, size, generation, silicon) {
  require(typeof generation === 'bigint' && generation > 0n && generation <= max)
  const bytes = new Uint8Array(size)
  bytes.set(enc.encode(magic))
  const v = view(bytes)
  v.setUint16(8, 1, true)
  v.setUint16(10, size, true)
  v.setBigUint64(12, generation, true)
  v.setBigUint64(20, id(silicon), true)
  return bytes
}
function finish(bytes) {
  view(bytes).setUint32(124, crc([...bytes.slice(0,124), ...bytes.slice(128)]), true)
  return bytes
}
function aliases(bytes, names, offset) {
  require(names instanceof Map && names.size <= 128)
  bytes[offset] = names.size
  bytes.fill(255,380)
  let at = 380
  for (const [key, alias] of [...names].sort(([a],[b]) => a < b ? -1 : a > b ? 1 : 0)) {
    require(typeof alias === 'string' && /^[A-Za-z0-9 _.-]{1,24}$/.test(alias) && alias.trim())
    view(bytes).setBigUint64(at, id(key), true)
    let bits = 0n
    for (const c of [...alias].reverse()) bits = bits * 128n + BigInt(c.charCodeAt(0))
    for (let i=0; i<21; i++, bits >>= 8n) bytes[at+8+i] = Number(bits & 255n)
    at += 29
  }
}
export function records({target, silicon, generation, group, epoch, name, key, names,
                         role='RC', runtime_modes, lora=0, loraProfile='lr', battery=0, rotation=0, mapGeneration, prefsGeneration}) {
  const ht = target === 'ht1'
  const dualHV4 = target === 'hv4' && Array.isArray(runtime_modes) &&
    runtime_modes.length === 2 && runtime_modes[0] === 'GM' && runtime_modes[1] === 'RC'
  require(ids.has(target) && (role === 'RC' || (role === 'GM' && (ht || target === 't096' || dualHV4))))
  require(Number.isInteger(epoch) && epoch > 0 && epoch <= 0xffffffff)
  require(key instanceof Uint8Array && key.length === 32 && key.some(Boolean))
  require(typeof name === 'string' && !/[\x00-\x1f\x7f-\x9f\u2028-\u202e\u2066-\u2069\ud800-\udfff]/u.test(name))
  const text = enc.encode(name)
  require(text.length > 0 && text.length <= 24)
  require(battery === 0 || (target === 't096' && [1,2].includes(battery)))
  require(rotation === 0 || (target === 'n30' && rotation === 1))
  const E = header(ht ? 'PTOBHT01' : 'PTOBPRV1', ht ? 4092 : 128, generation, silicon)
  view(E).setBigUint64(28, id(group), true)
  view(E).setUint32(36, epoch, true)
  require(lora === 0 || (['hv4','n30','w12','twatch'].includes(target) && [1,3].includes(lora)) || ((ht || target === 't096') &&
      (lora === 1 || lora === 3 || (lora === 2 && role === 'GM'))))
  E.set([1, role === 'GM' ? 1 : 2, text.length, lora], 40)
  require(loraProfile === 'lr' || (['mr','sr','hf'].includes(loraProfile) && lora !== 0))
  if (loraProfile !== 'lr') E[101] = loraProfile === 'mr' ? 9 : loraProfile === 'sr' ? 10 : 11
  E.set(text, 44)
  E.set(key, 68)
  if (ht) {
    E.fill(255,128,380)
    aliases(E,names,100)
    return {E:finish(E)}
  }
  function display(kind, gen, rows) {
    const d = header('PTOBDSP1',4092,gen,silicon)
    view(d).setBigUint64(28,generation,true)
    d.set([ids.get(target),kind],36)
    d.set([kind === 3 ? rotation : 0, battery],128)
    aliases(d,rows,38)
    return finish(d)
  }
  const result = {E:finish(E), M:display(2,mapGeneration,names)}
  if (target === 'n30') result.P = display(3,prefsGeneration,new Map())
  return result
}

export function identify(line, binding) {
  require(typeof line === 'string' && line.length <= 1024 && line.endsWith('\n'))
  // Device replies are flat JSON with ASCII keys and unescaped identity fields.
  require(!line.includes('\\') && !line.slice(0,-1).includes('\n'))
  const keys = [...line.matchAll(/"([^"]+)"\s*:/g)].map(m => m[1])
  require(keys.length === new Set(keys).size)
  const r = JSON.parse(line, (k,v,context) => {
    if (!['generation','map_generation','prefs_generation'].includes(k)) return v
    require(typeof v === 'number' && /^\d{1,20}$/.test(context?.source ?? ''))
    const value = BigInt(context.source)
    require(value <= max)
    return value
  })
  require(r !== null && Object.keys(r).length === keys.length)
  require(r.setup === true && r.p4 === 1 && ids.has(r.target) && r.target === binding.target &&
          r.silicon === binding.silicon && r.source === binding.source && typeof r.source === 'string' &&
          r.source.length && Number.isInteger(r.next) && r.next > 0 && r.next <= 65535)
  id(r.silicon)
  id(r.boot)
  return r
}

export function frame(r, op, body) {
  require(body instanceof Uint8Array && body.length <= 64 && ['E','M','P','K','W','B'].includes(op))
  require(Number.isInteger(r.next) && r.next > 0 && r.next < 65535)
  const data = new Uint8Array(24+body.length)
  const v = view(data)
  v.setBigUint64(0,id(r.silicon),true)
  v.setBigUint64(8,id(r.boot),true)
  v.setUint16(16,r.next,true)
  data.set([op.charCodeAt(0),body.length,...body],18)
  v.setUint32(data.length-4,crc(data.subarray(0,-4)),true)
  return 'P4'+Array.from(data,b => b.toString(16).padStart(2,'0')).join('')+'\n'
}

// Blank and replacement operations have separate entry points. The caller supplies an exclusive, deadline-bound
// exchange. On any error close the session and reconcile on a fresh boot.
export async function provisionBlank(exchange, binding, options) {
  return provision(exchange, binding, options, null)
}

// Caller must explicitly review both active banks and their observed generations.
export async function replaceT096(exchange, binding, options, expected) {
  require(binding.target === 't096' && expected &&
          [expected.generation,expected.mapGeneration].every(g => typeof g === 'bigint' && g > 0n && g < max))
  return provision(exchange, binding, options, expected)
}

// Bind all dependent records to the replacement enrollment, including rotation.
// The caller must match source and runtime_modes to the same reviewed image.
export async function replaceESP(exchange, binding, options, expected) {
  require(['n30','w12','hv4','ss3','corese','twatch'].includes(binding.target) && expected)
  const generations = [expected.generation, expected.mapGeneration]
  if (binding.target === 'n30') generations.push(expected.prefsGeneration)
  require(generations.every(g => typeof g === 'bigint' && g > 0n && g < max))
  return provision(exchange, binding, options, expected)
}

export async function replaceHT1(exchange, binding, options, expected) {
  require(binding.target === 'ht1' && expected && typeof expected.generation === 'bigint' &&
          expected.generation > 0n && expected.generation < max)
  return provision(exchange, binding, options, expected)
}

export async function updateT096Map(exchange, binding, options, expected) {
  require(binding.target === 't096' && expected &&
          [expected.generation,expected.mapGeneration].every(g => typeof g === 'bigint' && g > 0n && g < max))
  return provision(exchange, binding, options, expected, true)
}

async function provision(exchange, binding, options, expected, mapOnly=false) {
  const status = async () => identify(await exchange('identify\n',3000),binding)
  let r = await status()
  const boot = r.boot
  const fields = {E:['storage','generation'], M:['map_state','map_generation'], P:['prefs_state','prefs_generation']}
  if (expected) require(r.boot === expected.boot && r.next === expected.next &&
                        r.generation === expected.generation && (r.target === 'ht1' || r.map_generation === expected.mapGeneration))
  if (expected && r.target === 'n30') require(r.prefs_generation === expected.prefsGeneration)
  const pages = records({...options, target:r.target, silicon:r.silicon, runtime_modes:binding.runtime_modes,
                         generation:mapOnly ? r.generation : r.generation+1n, mapGeneration:expected ? r.map_generation+1n : 1n, prefsGeneration:expected && r.target === 'n30' ? r.prefs_generation+1n : 1n})
  for (const op of Object.keys(pages)) {
    const [state,gen] = fields[op]
    require(expected ? r[state] === 3 : r[state] === 1 && r[gen] === 0n)
  }
  if (mapOnly) delete pages.E
  require(r.next + 1 + Object.values(pages).reduce((n,p) => n+2+Math.ceil(p.length/64),0) < 65535)
  async function send(op, data, expected, deadline) {
    const timeout = Math.min(2000,deadline-performance.now())
    require(timeout > 0)
    const reply = await exchange(frame(r,op,data),timeout)
    require(reply === 'P4 '+(r.next+1)+' '+expected+'\n' && performance.now() < deadline)
    r.next++
  }
  for (const [op,page] of Object.entries(pages)) {
    const deadline = performance.now()+60000
    const body = new Uint8Array(40)
    view(body).setBigUint64(0,r[fields[op][1]],true)
    body.set(new Uint8Array(await crypto.subtle.digest('SHA-256',page)),8)
    await send(op,body,'OK',deadline)
    for (let i=0; i<page.length; i+=64) await send('W',page.subarray(i,i+64),'OK',deadline)
    await send('K',enc.encode(op),'SAVED',deadline)
    const next = await status()
    const [state,gen] = fields[op]
    require(next.boot === boot && next.next === r.next && next[state] === 3 && next[gen] === r[gen]+1n)
    for (const prev of mapOnly ? ['E','M'] : Object.keys(pages)) {
      const [bank,sequence] = fields[prev]
      // Both dependent banks go stale until each replacement commits.
      const stale = expected && op === 'E' && (prev === 'M' || prev === 'P')
      if (prev !== op) require(next[bank] === (stale ? 4 : r[bank]) && next[sequence] === r[sequence])
    }
    r = next
  }
  await send('B',new Uint8Array(),'REBOOT',performance.now()+2000)
  return {previousBoot:boot, needsReconnect:true}
}
