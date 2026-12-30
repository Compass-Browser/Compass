// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The player page's only way out: messages to and from Compass (main.js).
'use strict';
const {contextBridge, ipcRenderer} = require('electron');

contextBridge.exposeInMainWorld('compass', {
  post: (message) => ipcRenderer.send('post', message),
  onRelay: (callback) => {
    ipcRenderer.on('relay', (_, message, data) => callback(message, data));
    ipcRenderer.send('ready');
  },
});
