// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Offline transport contract only. No device API, network or persistent keys.
import assert from 'node:assert/strict'
import { generateKeyPairSync, sign, webcrypto } from 'node:crypto'
import { readFile } from 'node:fs/promises'
import { join } from 'node:path'

const { subtle } = webcrypto
const dir = process.argv[2]
const bytes = await readFile(join(dir, 'ptob-manifest-v1.json'))
const { publicKey, privateKey } = generateKeyPairSync('ed25519')
const signature = sign(null, bytes, privateKey)
const key = await subtle.importKey('spki', publicKey.export({type:'spki', format:'der'}),
                                    'Ed25519', false, ['verify'])
const preview = JSON.parse(bytes)
assert.equal(preview.status, 'unsigned-review')
assert.equal(preview.release_approved, false)
assert.ok(preview.images.length)

async function check(raw, sig, pin, fetchFile, revoked = new Set()) {
  assert.ok(await subtle.verify('Ed25519', key, sig, raw))
  const catalog = JSON.parse(raw)
  assert.equal(catalog.repository, 'yantisj2/PToB')
  assert.equal(catalog.format, 1)
  assert.equal(catalog.tag, pin.tag)
  assert.equal(catalog.channel, pin.channel)
  assert.ok(!revoked.has(pin.tag))
  const rows = catalog.images.filter(row => row.board === pin.board)
  assert.equal(rows.length, 1)
  const [row] = rows
  assert.equal(row.version, pin.version)
  assert.ok(!revoked.has(row.sha256))
  assert.match(row.file, /^ptob-(t096|ht1|hv4|w12|n30)-\d+\.\d+\.\d+\.bin$/)
  assert.equal(row.file, 'ptob-' + pin.board + '-' + pin.version + '.bin')
  const data = await fetchFile(row.file)
  assert.equal(data.length, row.size_bytes)
  const hash = await subtle.digest('SHA-256', data)
  assert.equal(Buffer.from(hash).toString('hex'), row.sha256)
  assert.equal(row.install_allowed, false)
  return 'review only'
}

for (const row of preview.images) {
  const pin = {tag: preview.tag, channel: preview.channel, board: row.board, version: row.version}
  const load = name => readFile(join(dir, name))
  assert.equal(await check(bytes, signature, pin, load), 'review only')
  const wrong = sign(null, bytes, generateKeyPairSync('ed25519').privateKey)
  await assert.rejects(check(bytes, wrong, pin, load))
  await assert.rejects(check(Buffer.concat([bytes, Buffer.from(' ')]), signature, pin, load))
  for (const field of Object.keys(pin)) {
    await assert.rejects(check(bytes, signature, {...pin, [field]: 'other'}, load))
  }
  for (const value of [pin.tag, row.sha256]) {
    await assert.rejects(check(bytes, signature, pin, load, new Set([value])))
  }
  const image = await load(row.file)
  await assert.rejects(check(bytes, signature, pin, () => { throw Error('missing') }))
  await assert.rejects(check(bytes, signature, pin, () => image.subarray(1)))
  image[0] ^= 1
  await assert.rejects(check(bytes, signature, pin, () => image))
  console.log(row.board, 'verified offline with temporary test key, installation disabled')
}
