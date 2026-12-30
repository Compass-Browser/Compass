// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The Widevine helper (docs/design/widevine-helper.md): a windowless app on
// castlabs' Electron (ECS), signed for Widevine's Verified Media Path. It
// plays protected audio for Compass, which has no such signature. Compass
// starts it with the name of a pipe that only it serves, and sends each
// player's MSE operations and key requests; nothing decrypted goes back.
//
// Frames, both ways: [u32 LE: bytes after this field][u32 LE: JSON bytes]
// [JSON][binary]. The JSON names a player page:
//   to the helper    {page, op: "open" | "close"} or {page, m}
//                    (binary: an append's bytes)
//   to Compass       {ready} or {error}, {page, m}, {page, gone: true}
'use strict';
const {app, BrowserWindow, components, ipcMain, protocol, session} =
    require('electron');
const fs = require('fs');
const net = require('net');
const path = require('path');

const SCHEME = 'compass-player';
const PAGE_URL = `${SCHEME}://player/player.html`;
const FILES = {
  '/player.html': 'text/html; charset=utf-8',
  '/player.js': 'text/javascript; charset=utf-8',
};
const CSP = `default-src 'none'; script-src 'self'; media-src blob:; ` +
    `style-src 'unsafe-inline'`;
const MAX_FRAME = 256 * 1024 * 1024;

const pipeName = app.commandLine.getSwitchValue('compass-pipe');
const dataDir = app.commandLine.getSwitchValue('compass-data');
if (!pipeName || !dataDir) {
  // Started by hand: there's nothing to play.
  app.exit(2);
}

app.setPath('userData', dataDir);
// Compass shows what plays, and has the media keys.
app.commandLine.appendSwitch(
    'disable-features', 'HardwareMediaKeyHandling,MediaSessionService');
app.commandLine.appendSwitch('autoplay-policy', 'no-user-gesture-required');
// It shows nothing and loads nothing, so it needs no process for either.
app.commandLine.appendSwitch('disable-gpu');
app.commandLine.appendSwitch('in-process-gpu');
app.commandLine.appendSwitch('enable-features', 'NetworkServiceInProcess2');
if (process.platform === 'darwin') {
  app.setActivationPolicy('accessory');  // Development only.
}
// EME needs a secure context.
protocol.registerSchemesAsPrivileged([
  {scheme: SCHEME, privileges: {standard: true, secure: true}},
]);

const pages = new Map();  // page id -> {window, ready, queue}
const pageOf = new Map();  // webContents id -> page id
let socket;

function send(message) {
  if (!socket || socket.destroyed) {
    return;
  }
  const json = Buffer.from(JSON.stringify(message));
  const head = Buffer.alloc(8);
  head.writeUInt32LE(json.length + 4, 0);
  head.writeUInt32LE(json.length, 4);
  socket.write(Buffer.concat([head, json]));
}

function openPage(id) {
  // No storage is kept: the site, in Compass, has the session.
  const window = new BrowserWindow({
    show: false,
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      partition: `player-${id}`,
      backgroundThrottling: false,
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
    },
  });
  const page = {window, ready: false, queue: []};
  pages.set(id, page);
  const contents = window.webContents;
  const contentsId = contents.id;
  pageOf.set(contentsId, id);
  const own = contents.session;
  own.protocol.handle(SCHEME, serve);
  // Only its own files; the helper has no use for the network.
  own.webRequest.onBeforeRequest((details, callback) => {
    const url = details.url;
    callback({cancel: !url.startsWith(`${SCHEME}:`) &&
                      !url.startsWith('blob:')});
  });
  own.setPermissionRequestHandler((_, permission, callback) =>
      callback(permission === 'mediaKeySystem'));
  contents.setWindowOpenHandler(() => ({action: 'deny'}));
  contents.on('will-navigate', (event) => event.preventDefault());
  contents.on('render-process-gone', () => {
    send({page: id, gone: true});
    closePage(id);
  });
  window.on('closed', () => pageOf.delete(contentsId));
  window.loadURL(PAGE_URL).catch(() => {
    if (pages.get(id) === page) {
      send({page: id, gone: true});
      closePage(id);
    }
  });
}

function closePage(id) {
  const page = pages.get(id);
  if (page) {
    pages.delete(id);
    page.window.destroy();
  }
}

function serve(request) {
  const name = new URL(request.url).pathname;
  if (!Object.hasOwn(FILES, name)) {
    return new Response(null, {status: 404});
  }
  return new Response(fs.readFileSync(path.join(__dirname, name.slice(1))), {
    headers: {'content-type': FILES[name], 'content-security-policy': CSP},
  });
}

function onFrame(message, data) {
  if (message.op === 'open') {
    openPage(message.page);
  } else if (message.op === 'close') {
    closePage(message.page);
  } else if (message.m) {
    const page = pages.get(message.page);
    if (!page) {
      return;
    }
    if (page.ready) {
      page.window.webContents.send('relay', message.m, data);
    } else {
      page.queue.push([message.m, data]);
    }
  }
}

ipcMain.on('ready', (event) => {
  const page = pages.get(pageOf.get(event.sender.id));
  if (page && !page.ready) {
    page.ready = true;
    for (const [m, data] of page.queue.splice(0)) {
      page.window.webContents.send('relay', m, data);
    }
  }
});
ipcMain.on('post', (event, m) => {
  const id = pageOf.get(event.sender.id);
  if (pages.has(id)) {
    send({page: id, m});
  }
});

// Calls `onFrame` for each whole frame in the stream's chunks.
function frames(onFrame) {
  let chunks = [];
  let size = 0;
  let wanted = 4;
  return (chunk) => {
    chunks.push(chunk);
    size += chunk.length;
    while (size >= wanted) {
      const all = chunks.length === 1 ? chunks[0] : Buffer.concat(chunks, size);
      const length = all.readUInt32LE(0);
      if (length < 4 || length > MAX_FRAME) {
        throw new Error(`bad frame: ${length}`);
      }
      if (size < 4 + length) {
        chunks = [all];
        wanted = 4 + length;
        return;
      }
      const jsonEnd = 8 + all.readUInt32LE(4);
      if (jsonEnd > 4 + length) {
        throw new Error('bad frame: JSON');
      }
      onFrame(JSON.parse(all.toString('utf8', 8, jsonEnd)),
              all.subarray(jsonEnd, 4 + length));
      const rest = all.subarray(4 + length);
      chunks = rest.length ? [rest] : [];
      size = rest.length;
      wanted = 4;
    }
  };
}

// Players come and go: with none open, the helper stays until Compass
// closes the pipe.
app.on('window-all-closed', () => {});

app.whenReady().then(() => {
  socket = net.connect(pipeName);
  // Compass went, or doesn't need the helper any more.
  socket.on('close', () => app.exit(0));
  socket.on('error', () => app.exit(1));
  socket.on('connect', async () => {
    let failure;
    try {
      // The first time, this downloads the CDM from Google.
      await components.whenReady();
    } catch (e) {
      failure = e;
    }
    if (failure) {
      send({error: `Widevine isn't available: ${failure.message}`});
      socket.end();
      return;
    }
    send({ready: true});
    const read = frames(onFrame);
    socket.on('data', (chunk) => {
      try {
        read(chunk);
      } catch (e) {
        console.error('Widevine helper:', e);
        app.exit(1);
      }
    });
  });
});
