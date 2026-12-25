// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Publication accepts an approved manifest, never a signing key or a device image path.
import { readFile, lstat } from 'node:fs/promises';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';
import { isDeepStrictEqual } from 'node:util';
import {
  verifyCatalog,
  selectReleases,
  manifestName,
  signatureName,
  tagPattern,
  sha,
} from './firmware-catalog.mjs';
import { pin } from './firmware-pin.mjs';
function requireOK(condition, message) {
  if (!condition) throw Error(message);
}
async function file(dir, name, limit) {
  const path = join(dir, name),
    info = await lstat(path);
  requireOK(info.isFile() && info.size <= limit, 'Invalid file ' + name);
  return readFile(path);
}
export async function bundle(preview, approval, trust = pin) {
  const manifest = await file(approval, manifestName, 65536),
    signature = await file(approval, signatureName, 64);
  return verifyBundle(preview, manifest, signature, trust);
}
export async function verifyBundle(preview, manifest, signature, trust = pin) {
  const raw = await file(preview, manifestName, 65536),
    original = JSON.parse(raw);
  const { manifest: m } = await verifyCatalog(
    { manifest: manifest.toString('base64'), signature: signature.toString('base64') },
    trust,
  );
  requireOK(
    m.release_approved === true &&
      m.tag !== trust.tag &&
      !m.tag.endsWith('.') &&
      !m.tag.endsWith('.lock'),
    'Expected a new approved release',
  );
  const normalized = {
    ...m,
    status: 'unsigned-review',
    release_approved: false,
    supported_upgrades: [],
    images: m.images.map((row) => ({ ...row, install_allowed: false })),
  };
  delete normalized.radio_startup;
  requireOK(
    isDeepStrictEqual(normalized, original),
    'Approval differs from the inspected common preview',
  );
  const assets = new Map([
    [manifestName, manifest],
    [signatureName, signature],
  ]);
  for (const row of m.images) {
    const bytes = await file(preview, row.file, row.size_bytes);
    requireOK(
      bytes.length === row.size_bytes && (await sha(bytes)) === row.sha256,
      'Changed application ' + row.board,
    );
    assets.set(row.file, bytes);
  }
  return { m, assets };
}
const repo = '/repos/yantisj2/PToB';
export async function publish({ m, assets }, token, send = fetch) {
  requireOK(token, 'Set GH_TOKEN only for publication');
  const request = async (
    path,
    { method = 'GET', json, bytes, download = false, missing = false } = {},
  ) => {
    const host = bytes ? 'uploads.github.com' : 'api.github.com';
    const headers = {
      Authorization: 'Bearer ' + token,
      Accept: download ? 'application/octet-stream' : 'application/vnd.github+json',
      'User-Agent': 'PToB-release',
    };
    if (bytes || json)
      headers['Content-Type'] = bytes ? 'application/octet-stream' : 'application/json';
    let r = await send('https://' + host + repo + path, {
      method,
      headers,
      body: bytes ?? JSON.stringify(json),
      redirect: 'manual',
      signal: AbortSignal.timeout(45000),
    });
    if (missing) {
      requireOK(r.status === 404, 'Tag already exists or cannot be checked');
      return;
    }
    if (download && r.status === 302) {
      const url = new URL(r.headers.get('location'));
      requireOK(
        url.origin === 'https://release-assets.githubusercontent.com' &&
          !url.username &&
          !url.password,
        'Unexpected download host',
      );
      r = await send(url, { redirect: 'error', signal: AbortSignal.timeout(45000) });
    }
    requireOK(r.ok, 'GitHub request failed ' + method + ' ' + path + ' (' + r.status + ')');
    return download ? Buffer.from(await r.arrayBuffer()) : r.json();
  };
  const tagPath = '/git/ref/tags/' + m.tag;
  requireOK(
    (await request('/commits/' + m.source_commit)).sha === m.source_commit,
    'Push the reviewed source first',
  );
  await request(tagPath, { missing: true });
  if (m.channel === 'stable')
    requireOK(
      /^firmware-v1-[a-z0-9]/.test(m.tag) && !/(?:^|[.-])rc[.-]?[0-9]*(?:[.-]|$)/.test(m.tag),
      'Expected a stable firmware-v1- tag without an RC suffix',
    );
  const labels = {
    t096: 'T096', ht1: 'HT1', n30: 'Heltec V3 (N30)', hv4: 'Heltec V4',
    w12: 'W12', corese: 'CoreS3-SE', ss3: 'StickS3', twatch: 'T-Watch',
  };
  const metadata = {
    tag_name: m.tag,
    target_commitish: m.source_commit,
    name: 'PToB v1 · ' + m.images.map(row => labels[row.board] + ' ' + row.version).join(', '),
    body: [
      '[Open the PToB flasher](https://ptob.dev/flasher/) in desktop Chrome. Choose your clock to see compatible updates.',
      '',
      'These applications use the PToB v1 wire format. Each board has its own build number. No mesh credentials are included.',
      '',
      ...m.images.map(row => '- **' + labels[row.board] + '** · ' + row.version + ' · ' +
        row.runtime_modes.join('/') + ' · ' + row.layout + (row.install_allowed
          ? ' · Only signed upgrade paths are supported.'
          : ' · Download only. No automatic installation or upgrade.')),
      '',
      'These are raw application binaries. Do not flash at address zero or copy to a UF2 drive. Preserve the bootloader, settings and diagnostics.',
      '',
      'Verify the detached Ed25519 signature against the pinned release key and check the application SHA-256 before use.',
      'Source commit ' + m.source_commit,
    ].join('\n'),
    prerelease: m.channel === 'prerelease',
    make_latest: 'false',
  };
  const draft = await request('/releases', { method: 'POST', json: { ...metadata, draft: true } });
  requireOK(draft.draft && Number.isSafeInteger(draft.id), 'Expected new draft');
  const endpoint = '/releases/' + draft.id;
  const expected = new Map();
  for (const [name, bytes] of assets) {
    const a = await request(endpoint + '/assets?name=' + encodeURIComponent(name), {
      method: 'POST',
      bytes,
    });
    requireOK(
      Number.isSafeInteger(a.id) &&
        a.name === name &&
        a.state === 'uploaded' &&
        a.size === bytes.length &&
        a.digest === 'sha256:' + (await sha(bytes)),
      'Upload mismatch',
    );
    const back = await request('/releases/assets/' + a.id, { download: true });
    requireOK(back.equals(bytes), 'Draft readback failed');
    expected.set(name, a.id);
  }
  const checked = await request(endpoint);
  requireOK(
    checked.draft &&
      checked.tag_name === m.tag &&
      checked.target_commitish === m.source_commit &&
      checked.prerelease === metadata.prerelease &&
      checked.assets.length === expected.size &&
      checked.assets.every((a) => expected.get(a.name) === a.id),
    'Draft changed during review',
  );
  await request(tagPath, { missing: true });
  const published = await request(endpoint, {
    method: 'PATCH',
    json: { ...metadata, draft: false },
  });
  requireOK(
    published.draft === false &&
      published.tag_name === m.tag &&
      (await request(tagPath)).object.sha === m.source_commit,
    'Check the published release and tag',
  );
  return published.html_url;
}
export async function verifyLive({ m, assets }, send = fetch, trust = pin) {
  const get = async path => {
    const response = await send('https://ptob.dev/api/firmware/' + path, {
      redirect: 'error', credentials: 'omit', signal: AbortSignal.timeout(30000),
    });
    requireOK(response.ok, 'Live firmware unavailable: ' + path);
    return response;
  };
  const { releases, boards } = await (await get('catalog.json')).json();
  requireOK(Array.isArray(releases) && releases.length <= 8 && Array.isArray(boards),
    'Invalid live catalog');
  const catalogs = await Promise.all(releases.map(e => verifyCatalog(e, trust)));
  const selected = selectReleases(catalogs);
  for (const row of m.images) {
    const choice = selected.get(row.board);
    requireOK(boards.includes(row.board) && choice?.manifest.tag === m.tag,
      'Flasher does not select this release for ' + row.board);
    const envelope = releases[catalogs.findIndex(c => c.manifest === choice.manifest)];
    requireOK(envelope.manifest === assets.get(manifestName).toString('base64') &&
      envelope.signature === assets.get(signatureName).toString('base64'), 'Live approval differs');
    const response = await get(m.tag + '/' + row.file);
    requireOK(Number(response.headers.get('content-length')) === row.size_bytes &&
      assets.get(row.file).equals(Buffer.from(await response.arrayBuffer())),
      'Live application differs for ' + row.board);
  }
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  const [tag, approval, mode, ...more] = process.argv.slice(2);
  requireOK(
    tagPattern.test(tag) &&
      !tag.includes('..') &&
      approval &&
      (!mode || mode === '--publish' || mode === '--verify-live') &&
      !more.length,
    'Usage: node firmware/common/provisioning/publish_release.mjs TAG APPROVAL_DIRECTORY [--publish|--verify-live]',
  );
  const checked = await bundle(join('artifacts/local/release-previews', tag), approval);
  requireOK(tag === checked.m.tag, 'Wrong signed tag');
  console.log(tag, checked.m.source_commit, [...checked.assets.keys()]);
  if (mode === '--verify-live') {
    await verifyLive(checked);
    console.log('Production selection, signature and downloads match', tag);
  } else if (mode === '--publish') console.log(await publish(checked, process.env.GH_TOKEN));
  else console.log('Verified offline. No release created.');
}
