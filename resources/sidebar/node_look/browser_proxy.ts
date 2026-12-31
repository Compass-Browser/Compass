// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {PageCallbackRouter, PageHandlerFactory, PageHandlerRemote} from '../node_look.mojom-webui.js';

// Connection to the browser-side NodeLookPageHandler
// (node_look_ui.cc).
export class NodeLookBrowserProxy {
  callbackRouter: PageCallbackRouter = new PageCallbackRouter();
  handler: PageHandlerRemote = new PageHandlerRemote();

  constructor() {
    PageHandlerFactory.getRemote().createPageHandler(
        this.callbackRouter.$.bindNewPipeAndPassRemote(),
        this.handler.$.bindNewPipeAndPassReceiver());
  }

  static getInstance(): NodeLookBrowserProxy {
    return instance || (instance = new NodeLookBrowserProxy());
  }
}

let instance: NodeLookBrowserProxy|null = null;
