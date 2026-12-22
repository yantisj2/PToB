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
const preview = JSON.parse(bytes)
assert.equal(preview.status, 'unsigned-review')
assert.equal(preview.release_approved, false)
assert.ok(preview.images.length)

// Exercise the portable verifier with simulated independent pins.
import {verifyPreview} from '../../../tools/ptobctl/release.mjs'
const publicVerifier = await subtle.importKey('spki', publicKey.export({type:'spki', format:'der'}),
                                             'Ed25519', true, ['verify'])
for (const row of preview.images) {
  const pin = {tag:preview.tag, channel:preview.channel, board:row.board, version:row.version,
               commit:preview.source_commit, layout:row.layout, sha256:row.sha256}
  const input = {manifest:bytes, signature, key:publicVerifier, pin,
                 asset:await readFile(join(dir,row.file)), revoked:new Set()}
  assert.equal((await verifyPreview(input)).installAllowed,false)
  for (const field of Object.keys(pin)) {
    await assert.rejects(verifyPreview({...input,pin:{...pin,[field]:'../wrong'}}))
  }
  for (const id of [pin.tag,pin.sha256,Buffer.from(await subtle.digest('SHA-256',
      await subtle.exportKey('spki',publicVerifier))).toString('hex')]) {
    await assert.rejects(verifyPreview({...input,revoked:new Set([id])}))
  }
  await assert.rejects(verifyPreview({...input,manifest:Buffer.concat([bytes,Buffer.from(' ')])}))
  await assert.rejects(verifyPreview({...input,asset:input.asset.subarray(1)}))
  await assert.rejects(verifyPreview({...input,asset:undefined}))
  const wrong = sign(null, bytes, generateKeyPairSync('ed25519').privateKey)
  await assert.rejects(verifyPreview({...input,signature:wrong}))
  input.asset[0] ^= 1
  await assert.rejects(verifyPreview(input))
  console.log(row.board, 'verified offline, installation disabled')
}
