// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {PageHandler} from '../whats_new.mojom-webui.js';
import type {PageHandlerRemote} from '../whats_new.mojom-webui.js';

// compass://whats-new's connection to the browser
// (browser/ui/webui/whats_new/whats_new_ui.cc).
export class WhatsNewBrowserProxy {
  handler: PageHandlerRemote = PageHandler.getRemote();

  static getInstance(): WhatsNewBrowserProxy {
    return instance || (instance = new WhatsNewBrowserProxy());
  }

  static setInstance(proxy: WhatsNewBrowserProxy) {
    instance = proxy;
  }
}

let instance: WhatsNewBrowserProxy|null = null;
