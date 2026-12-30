// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// A document's player in the Widevine helper: the counterpart of the WebKit
// player's page (media/webkit/browser/webkit_player.html), with the same
// messages, for Chromium's MSE and EME. A media element plays a MediaSource
// that mirrors the page's in Compass, with the document's MediaKeys.
'use strict';

const post = (message) => window.compass.post(message);
const fail = (message) => post({op: 'error', message: String(message)});

// Infinity and NaN come as strings (JSON has neither).
const time = (value) => typeof value === 'string' ? Number(value) : value;
const near = (a, b) => a === b || Math.abs(a - b) < 1e-6;
const mimeType = (m) => m.codecs ? `${m.type}; codecs="${m.codecs}"` : m.type;
const idle = (buffer) => buffer.updating ?
    new Promise((resolve) =>
        buffer.addEventListener('updateend', resolve, {once: true})) :
    Promise.resolve();

const base64 = {
  decode: (s) => Uint8Array.from(atob(s), (c) => c.charCodeAt(0)),
  encode: (data) => {
    const bytes = new Uint8Array(data);
    let s = '';
    for (let i = 0; i < bytes.length; i += 0x8000) {
      s += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
    }
    return btoa(s);
  },
};

// The document's MediaKeys, by CDM id: promises, so that a player attached
// to a CDM waits for its keys.
const mediaKeysByCdm = new Map();
const sessions = new Map();  // our session id -> MediaKeySession
const cdmOfSession = new Map();  // our session id -> CDM id
let nextSession = 1;

// The tab's mute, which outlives players.
let muted = false;

// One of Compass's players: a media element of its own, as Chromium doesn't
// let an element that has played change its MediaKeys.
class Player {
  // `last` settles once the player before has let go of its MediaKeys,
  // which only one element can use.
  constructor(last) {
    this.last = last;
    this.gone = false;
    this.buffers = new Map();  // SourceBuffer id -> SourceBuffer
    this.seeks = [];
    this.seekAfterMetadata = null;
    this.video = document.createElement('video');
    this.video.muted = muted;
    this.mediaSource = new MediaSource();
    const opened = new Promise((resolve) => {
      this.mediaSource.addEventListener('sourceopen', resolve, {once: true});
    });
    // The page's operations, one at a time and in order.
    this.queue = opened;
    this.listen();
    this.video.src = URL.createObjectURL(this.mediaSource);
  }

  listen() {
    const on = (name, listener) => this.video.addEventListener(name, () => {
      if (!this.gone) {
        listener();
      }
    });
    for (const name of ['playing', 'pause', 'waiting', 'canplay', 'resize',
                        'durationchange']) {
      on(name, () => this.sendState());
    }
    on('loadedmetadata', () => {
      if (this.seekAfterMetadata !== null) {
        this.video.currentTime = this.seekAfterMetadata;
        this.seekAfterMetadata = null;
      }
      this.sendState();
    });
    on('seeked', () => {
      // A seek that superseded others answers them all.
      if (!this.video.seeking) {
        for (const seq of this.seeks.splice(0)) {
          post({op: 'seeked', seq});
        }
      }
      this.sendState();
    });
    on('ended', () => post({op: 'ended'}));
    on('error', () => {
      const error = this.video.error;
      fail(error ? `${error.code} ${error.message}` : 'media error');
    });
  }

  // Lets go of the element; settles once its MediaKeys are free.
  async dispose() {
    this.gone = true;
    this.video.pause();
    URL.revokeObjectURL(this.video.src);
    this.video.removeAttribute('src');
    this.video.load();
    await this.last;
    await this.video.setMediaKeys(null).catch(() => {});
  }

  enqueue(name, operation) {
    this.queue = this.queue.then(async () => {
      if (!this.gone) {
        await operation();
      }
    }).catch((e) => {
      if (!this.gone) {
        fail(`${name}: ${e}`);
      }
    });
  }

  async attach(cdm) {
    await this.last;
    const keys = await mediaKeysByCdm.get(cdm) || null;
    if (this.video.mediaKeys !== keys) {
      await this.video.setMediaKeys(keys);
    }
  }

  relay(m, data) {
    // Playback isn't queued: a seek waits for data the queue brings.
    switch (m.op) {
      case 'rate':
        if (m.rate === 0) {
          this.video.pause();
        } else {
          this.video.playbackRate = m.rate;
          this.video.play().catch((e) => {
            // A pause that came first, or a player on its way out.
            if (!this.gone && e.name !== 'AbortError') {
              fail(`play: ${e}`);
            }
          });
        }
        return;
      case 'seek':
        this.seeks.push(m.seq);
        if (this.video.readyState === HTMLMediaElement.HAVE_NOTHING) {
          // Setting currentTime now would only say where to start, and
          // never fire 'seeked'.
          this.seekAfterMetadata = time(m.time);
        } else {
          this.video.currentTime = time(m.time);
        }
        return;
      case 'volume':
        this.video.volume = m.volume;
        return;
      case 'cdm.attach':
        this.enqueue(m.op, () => this.attach(m.cdm));
        return;
    }
    this.enqueue(m.op, () => this.run(m, data));
  }

  async run(m, data) {
    const {mediaSource, buffers} = this;
    const buffer = buffers.get(m.id);
    switch (m.op) {
      case 'add':
        buffers.set(m.id, mediaSource.addSourceBuffer(mimeType(m)));
        return;
      case 'removeBuffer':
        if (buffer) {
          await idle(buffer);
          mediaSource.removeSourceBuffer(buffer);
          buffers.delete(m.id);
        }
        return;
      case 'append':
        await this.append(buffer, m, data);
        return;
      case 'abort':
        // Only an open source can be aborted; an ended one has nothing to.
        if (mediaSource.readyState === 'open') {
          buffer.abort();
        }
        return;
      case 'remove': {
        await idle(buffer);
        const start = time(m.start);
        const end = time(m.end);
        if (start < Math.min(end, mediaSource.duration || Infinity)) {
          buffer.remove(start, end);
          await idle(buffer);
        }
        return;
      }
      case 'changeType':
        await idle(buffer);
        buffer.changeType(mimeType(m));
        return;
      case 'mode':
        await idle(buffer);
        buffer.mode = m.sequence ? 'sequence' : 'segments';
        return;
      case 'groupStart':
        await idle(buffer);
        buffer.timestampOffset = time(m.time);
        return;
      case 'duration': {
        const duration = time(m.duration);
        await Promise.all([...buffers.values()].map(idle));
        if (mediaSource.readyState === 'open' && !Number.isNaN(duration)) {
          mediaSource.duration = duration;
        }
        return;
      }
      case 'endOfStream':
        await Promise.all([...buffers.values()].map(idle));
        if (mediaSource.readyState === 'open') {
          mediaSource.endOfStream(m.error ? 'decode' : undefined);
        }
        return;
    }
    throw new TypeError('unknown operation');
  }

  async append(buffer, m, data) {
    await idle(buffer);
    // Only what differs: in sequence mode, setting timestampOffset also sets
    // the group start timestamp.
    const offset = time(m.offset);
    const start = time(m.windowStart);
    const end = time(m.windowEnd);
    if (!near(buffer.timestampOffset, offset)) {
      buffer.timestampOffset = offset;
    }
    if (!near(buffer.appendWindowStart, start) ||
        !near(buffer.appendWindowEnd, end)) {
      // The start has to stay below the end all along.
      buffer.appendWindowStart = 0;
      buffer.appendWindowEnd = end;
      buffer.appendWindowStart = start;
    }
    buffer.appendBuffer(data);
    await idle(buffer);
  }

  sendState() {
    const {video} = this;
    const quality = video.getVideoPlaybackQuality();
    const haveEnough = video.readyState >= HTMLMediaElement.HAVE_FUTURE_DATA;
    const playing =
        !video.paused && !video.seeking && !video.ended && haveEnough;
    post({
      op: 'state',
      time: video.currentTime,
      rate: playing ? video.playbackRate : 0,
      haveEnough,
      width: video.videoWidth,
      height: video.videoHeight,
      totalFrames: quality.totalVideoFrames,
      droppedFrames: quality.droppedVideoFrames,
      duration: Number.isFinite(video.duration) ? video.duration :
                                                  String(video.duration),
      // Sound coming out, but for the tab's mute: the tab shows it.
      audible: playing && video.volume > 0,
    });
  }
}

// What the players on Compass's side can ask for; the site already chose
// its own configuration there.
const audio = (robustness) => [
  'audio/mp4; codecs="mp4a.40.2"',
  'audio/mp4; codecs="mp4a.40.5"',
  'audio/mp4; codecs="flac"',
  'audio/webm; codecs="opus"',
].map((contentType) => ({contentType, robustness}));
const video = (robustness) => [
  'video/mp4; codecs="avc1.640028"',
  'video/webm; codecs="vp09.00.10.08"',
].map((contentType) => ({contentType, robustness}));

async function createMediaKeys(keySystem) {
  const access = await navigator.requestMediaKeySystemAccess(keySystem, [{
    initDataTypes: ['cenc', 'webm', 'keyids'],
    audioCapabilities: audio('SW_SECURE_CRYPTO'),
    videoCapabilities: video('SW_SECURE_CRYPTO'),
    sessionTypes: ['temporary'],
  }, {
    // Clear Key, in tests, has no robustness.
    initDataTypes: ['cenc', 'webm', 'keyids'],
    audioCapabilities: audio(''),
    sessionTypes: ['temporary'],
  }]);
  return access.createMediaKeys();
}

function forget(session) {
  sessions.delete(session);
  cdmOfSession.delete(session);
}

async function createSession(m) {
  const id = `helper-${nextSession++}`;
  const cdm = m.cdm;
  const session = (await mediaKeysByCdm.get(cdm)).createSession('temporary');
  sessions.set(id, session);
  cdmOfSession.set(id, cdm);
  // The site hears of a session once it has its id, so what the session
  // says before generateRequest() is done waits for the reply.
  let early = [];
  const say = (message) => early ? early.push(message) : post(message);
  session.addEventListener('message', (e) => say({
    op: 'cdm.message', cdm, session: id, type: e.messageType,
    data: base64.encode(e.message),
  }));
  session.addEventListener('keystatuseschange', () => {
    const keys = [];
    session.keyStatuses.forEach((status, keyId) => {
      keys.push([base64.encode(keyId), status]);
    });
    say({op: 'cdm.keys', cdm, session: id, keys});
    if (Number.isFinite(session.expiration)) {
      say({op: 'cdm.expiration', cdm, session: id, time: session.expiration});
    }
  });
  session.closed.then(() => {
    forget(id);
    say({op: 'cdm.closed', cdm, session: id});
  });
  try {
    await session.generateRequest(m.initDataType, base64.decode(m.data));
  } catch (e) {
    forget(id);
    throw e;
  }
  return {
    result: {session: id},
    after: () => {
      const messages = early;
      early = null;
      messages.forEach(post);
    },
  };
}

async function runCdm(m) {
  switch (m.op) {
    case 'cdm.init':
      await mediaKeysByCdm.get(m.cdm);
      return {};
    case 'cdm.drop':
      // The CDM went, and its sessions with it.
      mediaKeysByCdm.delete(m.cdm);
      for (const [id, cdm] of [...cdmOfSession]) {
        if (cdm === m.cdm) {
          sessions.get(id).close().catch(() => {});
        }
      }
      return {};
    case 'cdm.cert': {
      const keys = await mediaKeysByCdm.get(m.cdm);
      await keys.setServerCertificate(base64.decode(m.data));
      return {};
    }
    case 'cdm.create':
      return createSession(m);
    case 'cdm.update':
      await sessionFor(m).update(base64.decode(m.data));
      return {};
    case 'cdm.close':
      await sessions.get(m.session)?.close();
      return {};
    case 'cdm.remove':
      await sessionFor(m).remove();
      return {};
  }
  throw new TypeError(`unknown ${m.op}`);
}

function sessionFor(m) {
  const session = sessions.get(m.session);
  if (!session) {
    throw new DOMException('The session is closed.', 'InvalidStateError');
  }
  return session;
}

let cdmQueue = Promise.resolve();
function relayCdm(m) {
  if (m.op === 'cdm.init') {
    const keys = createMediaKeys(m.keySystem);
    keys.catch(() => {});  // runCdm() reports it.
    mediaKeysByCdm.set(m.cdm, keys);
  }
  // In order among themselves, and apart from the media.
  cdmQueue = cdmQueue.then(() => runCdm(m)).then((done) => {
    if (m.seq !== undefined) {
      post({op: 'cdm.reply', cdm: m.cdm, seq: m.seq, ok: true, ...done.result});
    }
    done.after?.();
  }, (e) => {
    if (m.seq !== undefined) {
      post({op: 'cdm.reply', cdm: m.cdm, seq: m.seq, ok: false,
            name: e?.name || 'Error', error: String(e)});
    } else {
      fail(`${m.op}: ${e}`);
    }
  });
}

let player = new Player(Promise.resolve());

window.compass.onRelay((m, data) => {
  if (m.op === 'reset') {
    player = new Player(player.dispose());
  } else if (m.op === 'muted') {
    muted = m.muted;
    player.video.muted = muted;
  } else if (m.op.startsWith('cdm.') && m.op !== 'cdm.attach') {
    relayCdm(m);
  } else {
    player.relay(m, data);
  }
});
setInterval(() => player.sendState(), 250);
