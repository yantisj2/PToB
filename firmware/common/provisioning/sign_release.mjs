// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Offline only. Publication runs in a separate process with no signing dependency.
import { execFileSync } from 'node:child_process';
import { createPrivateKey, createPublicKey, generateKeyPairSync, sign } from 'node:crypto';
import { constants } from 'node:fs';
import { mkdir, mkdtemp, open, readFile, rename, rm, writeFile } from 'node:fs/promises';
import { isAbsolute, join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { manifestName, signatureName, sha, tagPattern } from './firmware-catalog.mjs';
import { pin } from './firmware-pin.mjs';
import { bundle, verifyBundle } from './publish_release.mjs';

function requireOK(ok, message) {
  if (!ok) throw Error(message);
}
function spki(key) {
  return createPublicKey(key).export({ type: 'spki', format: 'der' }).toString('base64');
}
export async function loadSigner(path, trust = pin) {
  requireOK(isAbsolute(path), 'Set an absolute path for ptob.releaseSigner');
  const handle = await open(path, constants.O_RDONLY | constants.O_NOFOLLOW | constants.O_NONBLOCK);
  try {
    const info = await handle.stat();
    requireOK(
      info.isFile() && info.size <= 16384 && info.uid === process.getuid() && !(info.mode & 0o077),
      'Expected an owner-only regular signer file (0600)',
    );
    const pem = await handle.readFile();
    try {
      const key = createPrivateKey(pem);
      requireOK(
        key.asymmetricKeyType === 'ed25519' && spki(key) === trust.key,
        'Signer does not match the pinned release key',
      );
      return key;
    } finally {
      pem.fill(0);
    }
  } finally {
    await handle.close();
  }
}
function configuredPath() {
  try {
    return execFileSync('git', ['config', '--local', '--get', 'ptob.releaseSigner'], {
      encoding: 'utf8',
    }).trimEnd();
  } catch {
    throw Error('Configure git config --local ptob.releaseSigner /absolute/path/to/key.pem');
  }
}

export async function review(preview, tag, policy, trust = pin) {
  requireOK(
    Object.keys(policy).sort().join(',') === 'radio_startup,supported_upgrades' &&
      typeof policy.radio_startup === 'boolean' &&
      Array.isArray(policy.supported_upgrades),
    'Expected explicit radio_startup and supported_upgrades',
  );
  const m = JSON.parse(await readFile(join(preview, manifestName)));
  requireOK(m.tag === tag, 'Wrong preview tag');
  m.status = m.channel === 'stable' ? 'signed-release' : 'signed-prerelease';
  m.release_approved = true;
  m.radio_startup = policy.radio_startup;
  m.supported_upgrades = policy.supported_upgrades;
  for (const row of m.images) {
    row.install_allowed = m.supported_upgrades.some((t) => t.board === row.board);
  }
  const bytes = Buffer.from(JSON.stringify(m) + '\n');
  // Exercise the exact catalog and application checks without using the real signer.
  const { privateKey } = generateKeyPairSync('ed25519');
  await verifyBundle(preview, bytes, sign(null, bytes, privateKey), {
    ...trust,
    key: spki(privateKey),
  });
  return bytes;
}

export async function seal(preview, approval, bytes, digest, key, trust = pin) {
  requireOK((await sha(bytes)) === digest, 'Review digest changed. Review the manifest again.');
  const signature = sign(null, bytes, key);
  await verifyBundle(preview, bytes, signature, trust);
  const staging = await mkdtemp(approval + '.tmp-');
  try {
    await writeFile(join(staging, manifestName), bytes, { mode: 0o600 });
    await writeFile(join(staging, signatureName), signature, { mode: 0o600 });
    await bundle(preview, staging, trust);
    try {
      await rename(staging, approval);
    } catch (err) {
      if (!['EEXIST', 'ENOTEMPTY'].includes(err.code)) throw err;
      const { assets } = await bundle(preview, approval, trust);
      requireOK(
        bytes.equals(assets.get(manifestName)) && signature.equals(assets.get(signatureName)),
        'Existing approval differs. Use a new tag.',
      );
      return 'Identical approval already verified';
    }
    return 'Signed and verified';
  } finally {
    await rm(staging, { recursive: true, force: true });
  }
}

async function main([mode, tag, digest, ...extra]) {
  if (mode === 'check' && tag === undefined) {
    await loadSigner(configuredPath());
    console.log('Signer matches pinned Ed25519 key. No files signed.');
    return;
  }
  requireOK(
    tagPattern.test(tag) &&
      !tag.includes('..') &&
      !extra.length &&
      ((mode === 'review' && digest === undefined) ||
        (mode === 'sign' && /^[a-f0-9]{64}$/.test(digest))),
    'Usage: sign_release.mjs check | review TAG | sign TAG REVIEW_SHA256',
  );
  const root = 'artifacts/local';
  const preview = join(root, 'release-previews', tag);
  const policy = JSON.parse(await readFile(join(root, 'release-policies', tag + '.json')));
  const bytes = await review(preview, tag, policy);
  if (mode === 'review') {
    console.log(JSON.stringify(JSON.parse(bytes), null, 2));
    console.log('Manifest SHA-256', await sha(bytes));
    return;
  }
  const key = await loadSigner(configuredPath());
  const approvals = join(root, 'approvals');
  await mkdir(approvals, { recursive: true, mode: 0o700 });
  console.log(await seal(preview, join(approvals, tag), bytes, digest, key), tag, digest);
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  main(process.argv.slice(2)).catch((err) => {
    console.error(
      err.path
        ? 'Release input unavailable (' + err.code + '). Check signer and preview paths.'
        : err.message,
    );
    process.exitCode = 1;
  });
}
