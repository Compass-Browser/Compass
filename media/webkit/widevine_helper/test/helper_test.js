// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Runs the helper as Compass does and plays Clear Key audio through it,
// muted: node helper_test.js <electron binary> <helper folder> <work folder>
// <encrypted.mp4> (docs/design/widevine-helper.md, "Checking it").
'use strict';
const assert = require('assert');
const {spawn} = require('child_process');
const fs = require('fs');
const net = require('net');
const path = require('path');

const [electron, app, work, mediaFile] = process.argv.slice(2);
const KID = Buffer.from('000102030405060708090a0b0c0d0e0f', 'hex');
const KEY = Buffer.from('00112233445566778899aabbccddeeff', 'hex');
const PIPE = process.platform === 'win32' ?
    `\\\\.\\pipe\\compass-helper-test-${process.pid}` :
    path.join(work, 'pipe');

let socket;
let received = [];
const waiting = [];
function send(message, data = Buffer.alloc(0)) {
  const json = Buffer.from(JSON.stringify(message));
  const head = Buffer.alloc(8);
  head.writeUInt32LE(4 + json.length + data.length, 0);
  head.writeUInt32LE(json.length, 4);
  socket.write(Buffer.concat([head, json, data]));
}
const relay = (m, data, page = 1) => send({page, m}, data);
function onMessage(message) {
  if (message.m?.op === 'error') {
    console.error('player error:', message.m.message);
  }
  received.push(message);
  for (const wait of [...waiting]) {
    wait();
  }
}
// The first message, from now on or not taken yet, that `match` accepts.
function take(what, match, ms = 15000) {
  return new Promise((resolve, reject) => {
    const timer = setTimeout(() => reject(new Error(`no ${what}; last: ` +
        JSON.stringify(received.slice(-4)))), ms);
    const look = () => {
      const i = received.findIndex(match);
      if (i < 0) {
        return;
      }
      clearTimeout(timer);
      waiting.splice(waiting.indexOf(look), 1);
      resolve(received.splice(i, 1)[0]);
    };
    waiting.push(look);
    look();
  });
}
const op = (name, more = () => true, page = 1) =>
    take(name, (r) => r.page === page && r.m?.op === name && more(r.m))
        .then((r) => r.m);
let seq = 100;
async function request(m, page = 1) {
  const id = seq++;
  relay({...m, seq: id}, undefined, page);
  return op('cdm.reply', (r) => r.seq === id, page);
}
async function state(what, more, page = 1) {
  received = received.filter((r) => r.page !== page || r.m?.op !== 'state');
  return op('state', more, page).catch((e) => {
    throw new Error(`${what}: ${e.message}`);
  });
}
const b64url = (b) => b.toString('base64url');

// Appends the file as a player does, in pieces that split anywhere.
function appendFile(id, page = 1) {
  const media = fs.readFileSync(mediaFile);
  relay({op: 'add', id, type: 'audio/mp4', codecs: 'mp4a.40.2'},
        undefined, page);
  for (let at = 0; at < media.length; at += 50000) {
    relay({op: 'append', id, chunk: 0, windowStart: 0, windowEnd: 'Infinity',
           offset: 0}, media.subarray(at, at + 50000), page);
  }
  relay({op: 'endOfStream', error: false}, undefined, page);
}

async function clearKeyCdm(cdm, page = 1) {
  relay({op: 'cdm.init', cdm, keySystem: 'org.w3.clearkey'}, undefined, page);
  const created = await request({
    op: 'cdm.create', cdm, initDataType: 'keyids',
    data: Buffer.from(JSON.stringify({kids: [b64url(KID)]})).toString('base64'),
  }, page);
  assert(created.ok, created.error);
  const message = await op('cdm.message', (m) => m.session === created.session,
      page);
  assert.equal(message.type, 'license-request');
  const updated = await request({
    op: 'cdm.update', cdm, session: created.session,
    data: Buffer.from(JSON.stringify({keys: [
      {kty: 'oct', kid: b64url(KID), k: b64url(KEY)}]})).toString('base64'),
  }, page);
  assert(updated.ok, updated.error);
  const keys = await op('cdm.keys', (m) => m.session === created.session,
      page);
  assert.deepEqual(keys.keys, [[KID.toString('base64'), 'usable']]);
  return created.session;
}

async function playFrom(from, seekSeq, page = 1) {
  relay({op: 'seek', seq: seekSeq, time: from}, undefined, page);
  await op('seeked', (m) => m.seq === seekSeq, page);
  relay({op: 'rate', rate: 1}, undefined, page);
  const playing = await state('playing', (m) => m.rate === 1 &&
      m.time > from + 0.3, page);
  assert(playing.time < from + 5, `at ${playing.time}`);
  assert(playing.haveEnough);
}

const tests = {
  async 'plays with keys, seeks and ends'() {
    await clearKeyCdm('a');
    relay({op: 'cdm.attach', cdm: 'a'});
    relay({op: 'volume', volume: 1});
    appendFile('one');
    await playFrom(0, 1);
    await playFrom(12, 2);
    relay({op: 'rate', rate: 0});
    const paused = await state('paused', (m) => m.rate === 0);
    const later = await state('still paused', (m) => m.rate === 0);
    assert(later.time - paused.time < 0.05);
    await playFrom(19, 3);
    await op('ended');
  },
  async 'a new player with the same keys, then other keys'() {
    relay({op: 'reset'});
    relay({op: 'cdm.attach', cdm: 'a'});
    appendFile('two');
    await playFrom(5, 4);
    await clearKeyCdm('b');
    // Straight after, as when a site makes its next player.
    relay({op: 'reset'});
    relay({op: 'cdm.attach', cdm: 'b'});
    appendFile('three');
    await playFrom(8, 5);
    relay({op: 'cdm.drop', cdm: 'a'});
  },
  async 'no keys, no sound'() {
    relay({op: 'reset'});
    appendFile('four');
    const silent = await state('state', () => true);
    assert.equal(silent.rate, 0);
    relay({op: 'rate', rate: 1});
    await new Promise((resolve) => setTimeout(resolve, 1000));
    assert.equal((await state('state', () => true)).time, 0);
    relay({op: 'reset'});
    received = received.filter((r) => r.m?.op !== 'error');
  },
  async 'refuses what a CDM would'() {
    const bad = await request({op: 'cdm.create', cdm: 'b',
                               initDataType: 'keyids', data: btoa('nonsense')});
    assert(!bad.ok);
    assert(bad.name);
    const closed = await request({op: 'cdm.update', cdm: 'b', session: 'gone',
                                  data: ''});
    assert.equal(closed.name, 'InvalidStateError');
  },
  async 'two pages play at once, and one ends alone'() {
    send({page: 3, op: 'open'});
    relay({op: 'muted', muted: true}, undefined, 3);
    // The same CDM id: a page only knows its own.
    await clearKeyCdm('b', 3);
    for (const page of [1, 3]) {
      relay({op: 'reset'}, undefined, page);
      relay({op: 'cdm.attach', cdm: 'b'}, undefined, page);
      appendFile('both', page);
    }
    await playFrom(2, 6);
    await playFrom(10, 7, 3);
    const one = await state('one', (m) => m.rate === 1);
    const three = await state('three', (m) => m.rate === 1, 3);
    assert(one.time < 8 && three.time > 10, `${one.time}, ${three.time}`);
    send({page: 3, op: 'close'});
    await state('one goes on', (m) => m.rate === 1 && m.time > one.time + 0.5);
    relay({op: 'rate', rate: 0});
  },
  async 'Widevine makes a licence request'() {
    send({page: 2, op: 'open'});
    relay({op: 'muted', muted: true}, undefined, 2);
    relay({op: 'cdm.init', cdm: 'w', keySystem: 'com.widevine.alpha'},
          undefined, 2);
    // A cenc pssh box for Widevine with one key id.
    const payload = Buffer.concat([Buffer.from([0x12, 0x10]), KID]);
    const box = Buffer.alloc(32);
    box.writeUInt32BE(32 + payload.length, 0);
    box.write('pssh', 4);
    Buffer.from('edef8ba979d64acea3c827dcd51d21ed', 'hex').copy(box, 12);
    box.writeUInt32BE(payload.length, 28);
    const created = await request({
      op: 'cdm.create', cdm: 'w', initDataType: 'cenc',
      data: Buffer.concat([box, payload]).toString('base64'),
    }, 2);
    assert(created.ok, created.error);
    const message = await op('cdm.message', () => true, 2);
    console.log('  request:', Buffer.from(message.data, 'base64').length,
                'bytes');
    send({page: 2, op: 'close'});
  },
};

async function main() {
  fs.rmSync(PIPE, {force: true});
  const server = net.createServer();
  await new Promise((resolve) => server.listen(PIPE, resolve));
  const connected = new Promise((resolve) => server.once('connection', resolve));
  const helper = spawn(electron, [app, `--compass-pipe=${PIPE}`,
      `--compass-data=${path.join(work, 'data')}`],
      {stdio: ['ignore', 'inherit', 'inherit']});
  const exited = new Promise((resolve) => helper.once('exit', resolve));
  let failed = 0;
  try {
    socket = await Promise.race([connected, exited.then((code) => {
      throw new Error(`the helper ended: ${code}`);
    })]);
    let bytes = Buffer.alloc(0);
    socket.on('data', (chunk) => {
      bytes = Buffer.concat([bytes, chunk]);
      while (bytes.length >= 4 && bytes.length >= 4 + bytes.readUInt32LE(0)) {
        const end = 4 + bytes.readUInt32LE(0);
        onMessage(JSON.parse(bytes.toString('utf8', 8, 8 + bytes.readUInt32LE(4))));
        bytes = bytes.subarray(end);
      }
    });
    await take('ready', (r) => r.ready, 120000);
    send({page: 1, op: 'open'});
    relay({op: 'muted', muted: true});
    for (const [name, test] of Object.entries(tests)) {
      try {
        await test();
        console.log('ok  ', name);
      } catch (e) {
        failed++;
        console.log('FAIL', name, e);
      }
    }
    socket.end();
    const code = await Promise.race([exited, new Promise((resolve) =>
        setTimeout(resolve, 5000, 'still running'))]);
    console.log(code === 0 ? 'ok  ' : 'FAIL', 'ends with its pipe:', code);
    failed += code === 0 ? 0 : 1;
  } finally {
    helper.kill();
    server.close();
  }
  process.exit(failed ? 1 : 0);
}
main().catch((e) => {
  console.error(e);
  process.exit(1);
});
