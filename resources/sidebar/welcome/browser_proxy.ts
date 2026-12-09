// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {PageHandler} from '../welcome.mojom-webui.js';
import type {PageHandlerRemote} from '../welcome.mojom-webui.js';

// compass://welcome's connection to the browser
// (browser/ui/webui/welcome/welcome_ui.cc).
export class WelcomeBrowserProxy {
  handler: PageHandlerRemote = PageHandler.getRemote();

  static getInstance(): WelcomeBrowserProxy {
    return instance || (instance = new WelcomeBrowserProxy());
  }

  static setInstance(proxy: WelcomeBrowserProxy) {
    instance = proxy;
  }
}

let instance: WelcomeBrowserProxy|null = null;
