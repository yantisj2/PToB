// Offline verification only. Caller supplies independent trusted pins and the
// complete download. No serial access or permission to install.
// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
function require(ok) {
  if (!ok) throw new Error('Firmware release verification failed')
}
const repository = 'yantisj2/PToB'
const digest = async data => Array.from(new Uint8Array(await crypto.subtle.digest('SHA-256',data)),
  byte => byte.toString(16).padStart(2,'0')).join('')

export function assetURL(pin) {
  require(typeof pin.tag === 'string' && /^[A-Za-z0-9][A-Za-z0-9._-]{0,79}$/.test(pin.tag) &&
    !pin.tag.includes('..') && !pin.tag.endsWith('.') && !pin.tag.endsWith('.lock'))
  require(['stable','prerelease'].includes(pin.channel) &&
    ['t096','ht1','w12','n30','hv4','corese','ss3','twatch'].includes(pin.board) &&
    typeof pin.version === 'string' && /^\d+\.\d+\.\d+$/.test(pin.version))
  return 'https://github.com/'+repository+'/releases/download/'+pin.tag+
         (pin.tag.startsWith('firmware-v1-') ? '/ptob-v1-' : '/ptob-')+pin.board+'-'+pin.version+'.bin'
}

export async function verifyPreview({manifest, signature, key, pin, revoked, asset}) {
  const url = assetURL(pin)
  require(manifest instanceof Uint8Array && manifest.length <= 65536 &&
    signature instanceof Uint8Array && signature.length === 64 &&
    asset instanceof Uint8Array && asset.length > 0 && asset.length <=
    (['corese','ss3','twatch'].includes(pin.board) ? 0x200000 : pin.board === 'hv4' ? 0x140000 : 0x100000))
  const raw = new Uint8Array(manifest)
  const image = new Uint8Array(asset)
  require(await crypto.subtle.verify('Ed25519',key,signature,raw))
  const catalog = JSON.parse(new TextDecoder('utf-8',{fatal:true}).decode(raw))
  require(catalog.repository === repository && catalog.format === 1 &&
    catalog.status === 'unsigned-review' && catalog.release_approved === false &&
    catalog.protocol === '1.0' && catalog.provisioning === 'P1' && catalog.setup === 'P4' &&
    catalog.tag === pin.tag && catalog.channel === pin.channel &&
    /^[0-9a-f]{40}$/.test(pin.commit) && catalog.source_commit === pin.commit &&
    catalog.supported_upgrades.length === 0 && catalog.supported_downgrades.length === 0 &&
    Array.isArray(catalog.images) && catalog.images.length <= 8 &&
    new Set(catalog.images.map(i=>i.board)).size === catalog.images.length)
  const row = catalog.images.find(i=>i.board === pin.board)
  require(row && row.install_allowed === false && row.version === pin.version &&
    row.file === url.split('/').pop() && row.size_bytes === image.length &&
    typeof pin.layout === 'string' && row.layout === pin.layout &&
    row.sha256 === pin.sha256 && row.sha256 === await digest(image))
  require(revoked instanceof Set && !revoked.has(pin.tag) && !revoked.has(row.sha256) &&
          !revoked.has(await digest(await crypto.subtle.exportKey('spki',key))))
  return Object.freeze({url, sha256:row.sha256, installAllowed:false})
}
