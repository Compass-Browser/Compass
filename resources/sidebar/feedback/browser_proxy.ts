// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import {PageHandler} from '../feedback.mojom-webui.js';
import type {PageHandlerRemote} from '../feedback.mojom-webui.js';

// compass://compass-feedback's connection to the browser
// (browser/ui/webui/feedback/feedback_ui.cc).
export class FeedbackBrowserProxy {
  handler: PageHandlerRemote = PageHandler.getRemote();

  static getInstance(): FeedbackBrowserProxy {
    return instance || (instance = new FeedbackBrowserProxy());
  }

  static setInstance(proxy: FeedbackBrowserProxy) {
    instance = proxy;
  }
}

let instance: FeedbackBrowserProxy|null = null;
