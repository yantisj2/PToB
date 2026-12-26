// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import test from 'node:test';
import assert from 'node:assert/strict';
import { generateKeyPairSync, sign } from 'node:crypto';
import { mkdtemp, writeFile, mkdir, rm, readFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { loadSigner, review, seal } from './sign_release.mjs';
import { bundle, publish, verifyLive } from './publish_release.mjs';
import { sha, manifestName, signatureName } from './firmware-catalog.mjs';
import { pin } from './firmware-pin.mjs';

test('approved preview only, exact draft payload, draft readback before tag publication', async (t) => {
  const dir = await mkdtemp(join(tmpdir(), 'ptob-publish-'));
  t.after(() => rm(dir, { recursive: true, force: true }));
  const approval = join(dir, 'approval');
  await mkdir(approval);
  const { publicKey, privateKey } = generateKeyPairSync('ed25519');
  const trust = {
    ...pin,
    key: publicKey.export({ format: 'der', type: 'spki' }).toString('base64'),
  };
  const data = Buffer.alloc(4096, 42);
  const file = 'ptob-v1-ht1-1.0.1.bin';
  const preview = {
    format: 1,
    repository: 'yantisj2/PToB',
    setup: 'P4',
    protocol: '1.0',
    provisioning: 'P1',
    tag: 'firmware-v1-ht1-1.0.1',
    channel: 'stable',
    status: 'unsigned-review',
    source_commit: 'a'.repeat(40),
    source_sha256: 'b'.repeat(64),
    release_approved: false,
    supported_upgrades: [],
    supported_downgrades: [],
    images: [
      {
        board: 'ht1',
        version: '1.0.1',
        chip: 'nRF52840',
        layout: 'HT1_COMBINED',
        load_address: 0x26000,
        application_end_exclusive: 0xd7000,
        erase_alignment: 4096,
        runtime_modes: ['GM', 'RC'],
        file,
        size_bytes: data.length,
        sha256: await sha(data),
        install_allowed: false,
      },
    ],
  };
  await writeFile(join(dir, manifestName), JSON.stringify(preview));
  await writeFile(join(dir, file), data);
  await writeFile(join(dir, 'unrelated.bin'), 'excluded');
  async function approve(m) {
    const raw = Buffer.from(JSON.stringify(m));
    await writeFile(join(approval, manifestName), raw);
    await writeFile(join(approval, signatureName), sign(null, raw, privateKey));
  }
  await t.test('pinned signer, exact review and repeatable offline approval', async () => {
    const path = join(dir, 'test.pem');
    await writeFile(path, privateKey.export({format:'pem',type:'pkcs8'}), {mode:0o600});
    await assert.rejects(loadSigner(path), /pinned/);
    const key = await loadSigner(path, trust);
    const policy = {radio_startup:true, supported_upgrades:[]};
    const raw = await review(dir, preview.tag, policy, trust);
    assert.deepEqual(await review(dir, preview.tag, policy, trust), raw);
    await assert.rejects(review(dir, preview.tag, {...policy, private:true}, trust));
    const out = join(dir, 'signed');
    const digest = await sha(raw);
    await assert.rejects(seal(dir, out, raw, '0'.repeat(64), key, trust), /digest/);
    await seal(dir, out, raw, digest, key, trust);
    assert.match(await seal(dir, out, raw, digest, key, trust), /Identical/);
    const changed = await review(dir, preview.tag, {...policy, radio_startup:false}, trust);
    await assert.rejects(seal(dir, out, changed, await sha(changed), key, trust), /differs/);
    const checked = await bundle(dir, out, trust);
    const envelope = {manifest:raw.toString('base64'),
      signature:checked.assets.get(signatureName).toString('base64')};
    const relay = (boards, bytes) => async url => url.endsWith('/catalog.json')
      ? Response.json({boards, releases:[envelope]})
      : new Response(bytes, {headers:{'content-length':String(data.length)}});
    await verifyLive(checked, relay(['ht1'], data), trust);
    await assert.rejects(verifyLive(checked, relay([], data), trust), /select/);
    await assert.rejects(verifyLive(checked, relay(['ht1'], Buffer.alloc(data.length)), trust), /differs/);
  });
  await approve(preview);
  await assert.rejects(bundle(dir, approval, trust));
  const m = { ...preview, status: 'signed-release', release_approved: true };
  await approve({ ...m, source_commit: 'c'.repeat(40) });
  await assert.rejects(bundle(dir, approval, trust), /differs/);
  await approve(m);
  const verified = await bundle(dir, approval, trust);
  assert.deepEqual([...verified.assets.keys()], [manifestName, signatureName, file]);
  await assert.rejects(bundle(dir, approval));
  await writeFile(join(dir, file), 'changed');
  await assert.rejects(bundle(dir, approval, trust), /Changed/);
  for (const corrupt of [true, false]) {
    const uploads = [],
      assets = [];
    let published = false,
      draft;
    const github = async (url, opt) => {
      const { pathname, searchParams, hostname } = new URL(url);
      assert.ok(['api.github.com', 'uploads.github.com'].includes(hostname));
      assert.ok(pathname.startsWith('/repos/yantisj2/PToB/'));
      if (pathname.includes('/commits/')) return Response.json({ sha: m.source_commit });
      if (pathname.includes('/git/ref/'))
        return published
          ? Response.json({ object: { sha: m.source_commit } })
          : new Response(null, { status: 404 });
      if (hostname === 'uploads.github.com') {
        const id = uploads.push(opt.body);
        const asset = {
          id,
          name: searchParams.get('name'),
          size: opt.body.length,
          state: 'uploaded',
          digest: 'sha256:' + (await sha(opt.body)),
        };
        assets.push(asset);
        return Response.json(asset);
      }
      if (pathname.includes('/assets/'))
        return new Response(corrupt ? 'changed' : uploads[Number(pathname.split('/').pop()) - 1]);
      if (opt.method === 'POST') {
        draft = { ...JSON.parse(opt.body), id: 7 };
        assert.equal(draft.name, 'PToB v1 · HT1 1.0.1');
        assert.equal(draft.prerelease, false);
        assert.equal(draft.make_latest, 'false');
        return Response.json(draft);
      }
      if (opt.method === 'PATCH') {
        assert.equal(assets.length, 3);
        published = true;
        return Response.json({ ...draft, draft: false, html_url: 'published' });
      }
      return Response.json({ ...draft, assets });
    };
    if (corrupt) await assert.rejects(publish(verified, 'test', github), /readback/);
    else assert.equal(await publish(verified, 'test', github), 'published');
    assert.equal(published, !corrupt);
  }
  // Optionally exercise the exact offline staged files, never using a release key.
  if (process.env.PTOB_PREVIEW) {
    const original = JSON.parse(await readFile(join(process.env.PTOB_PREVIEW, manifestName)));
    await approve({
      ...original,
      status: original.channel === 'stable' ? 'signed-release' : 'signed-prerelease',
      release_approved: true,
    });
    const actual = await bundle(process.env.PTOB_PREVIEW, approval, trust);
    assert.equal(actual.assets.size, original.images.length + 2);
    for (const row of original.images.filter(r => ['n30','w12','hv4'].includes(r.board))) {
      const upgrade = {
        board:row.board, transport:'ESP-ROM', readback:'app-and-tail', retention:'preserve',
        version:'0.0.0', source:'5'.repeat(64), commit:'6'.repeat(40), size:4096,
        sha256:'7'.repeat(64), md5:'8'.repeat(32), recovery:'firmware-prior',
        layout:row.required_partition_sector_sha256, boot_sha256:'9'.repeat(64),
        ...(row.slot==='app0'?{ota_sha256:'a'.repeat(64)}:{})
      };
      const signed = {
        ...actual.m, images:actual.m.images.map(r => r.board===row.board ? {...r,install_allowed:true}:r),
        supported_upgrades:[upgrade],
      };
      await approve(signed);
      await bundle(process.env.PTOB_PREVIEW, approval, trust);
      const alternate = async digest => {
        await approve({...signed,supported_upgrades:[{...upgrade,alternate_boot_sha256:digest}]});
        return bundle(process.env.PTOB_PREVIEW,approval,trust);
      };
      if (row.board === 'w12') await alternate('b'.repeat(64));
      else await assert.rejects(alternate('b'.repeat(64)));
      for (const bad of [null, '0', ['b'.repeat(64)], upgrade.boot_sha256])
        await assert.rejects(alternate(bad));
      for(const patch of [{layout:'invalid'}, {size:0}, {silicon:'personal'}, {version:row.version}]) {
        await approve({...signed,supported_upgrades:[{...upgrade,...patch}]});
        await assert.rejects(bundle(process.env.PTOB_PREVIEW,approval,trust));
      }
    }
  }
});
