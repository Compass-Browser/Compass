// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import WebKit

/// The Chrome Web Store's own install button, made to work here. The store
/// shows browsers other than Chrome a button that does nothing ("Add to
/// Desktop" on an iPad, disabled "Add to Chrome" elsewhere); on an
/// extension's page this script names it "Add to Compass" (or "Update in
/// Compass"), enables it, and a tap installs the extension as the page
/// menu's button does (ExtensionBar): the install sheet comes up.
///
/// The desktop renames the same button (browser/web_store), where Chrome's
/// own install flow does the rest.
@MainActor
enum WebStoreButton {
  /// Its own world: the page can't reach the handler.
  static let world = WKContentWorld.world(name: "CompassWebStore")
  static let handler = "compassWebStore"
  static let host = "chromewebstore.google.com"

  static func attach(_ controller: WKUserContentController, extensions: WebExtensions) {
    guard WebExtensions.isSupported else { return }
    controller.addUserScript(script)
    controller.addScriptMessageHandler(
      WebStoreButtonHandler(extensions), contentWorld: world, name: handler)
  }

  static func label(installed: Bool) -> String {
    installed ? String(localized: "Update in Compass") : String(localized: "Add to Compass")
  }

  /// The store renders the button as a <button> (its label a text node in
  /// a <span>), disabled until its own code relabels it ("Add to Desktop",
  /// "Aggiungi al desktop"), and moves between extensions without a load:
  /// an observer keeps it ours. It's found by that label (Chrome or Desktop
  /// in a short label; the class names are compiled and change), then kept:
  /// once it says Compass, the label no longer finds it.
  private static var script: WKUserScript {
    WKUserScript(
      source: """
        (() => {
          if (location.hostname !== '\(host)' || window.compassWebStore) return;
          window.compassWebStore = true;
          const post = (op) => window.webkit.messageHandlers.\(handler).postMessage({ op, url: location.href });
          const extensionID = () => (location.pathname.match(/^\\/detail\\/(?:[^/]+\\/)?([a-p]{32})(?:\\/|$)/) || [])[1];
          let taken = null;
          const find = () => {
            if (taken && taken.isConnected) return taken;
            taken = [...document.querySelectorAll('button')].find((b) => {
              const text = b.textContent.trim();
              return text.length < 40 && /\\b(Chrome|Desktop)\\b/i.test(text) && !/Enterprise/i.test(text);
            }) || null;
            return taken;
          };
          let shownFor = null, label = null, busy = false, error = null;

          const paint = () => {
            const button = find();
            if (!button || !label) return;
            if (button.disabled) button.disabled = false;
            if (button.getAttribute('aria-disabled')) button.removeAttribute('aria-disabled');
            if (button.getAttribute('aria-label') !== label) button.setAttribute('aria-label', label);
            const opacity = busy ? '0.6' : '';
            if (button.style.opacity !== opacity) button.style.opacity = opacity;
            const walker = document.createTreeWalker(button, NodeFilter.SHOW_TEXT);
            let text = null;
            for (let node = walker.nextNode(); node; node = walker.nextNode()) {
              if (node.data.trim()) { text = node; break; }
            }
            if (text) { if (text.data !== label) text.data = label; }
            else button.append(label);
            let note = document.getElementById('compass-web-store-note');
            if (!error) { note?.remove(); return; }
            if (!note) {
              note = document.createElement('div');
              note.id = 'compass-web-store-note';
              note.style.cssText = 'color:#d93025;font:13px/1.4 system-ui;margin-top:8px;max-width:320px';
            }
            const anchor = button.parentElement || button;
            if (note.previousElementSibling !== anchor) anchor.after(note);
            if (note.textContent !== error) note.textContent = error;
          };

          const refresh = async () => {
            const id = extensionID();
            if (!id) { shownFor = label = error = null; return; }
            if (id !== shownFor) { shownFor = id; label = null; error = null; }
            try {
              const answer = await post('label');
              if (extensionID() === id && answer) { label = answer; paint(); }
            } catch (e) {}
          };

          const ours = (event) => {
            const button = event.target instanceof Element && event.target.closest('button');
            return !!button && !!label && button === find() && !!extensionID();
          };
          // The store acts on the press, not only the click: none of it
          // reaches the store's listeners (the window's capture phase
          // comes first). The click itself still fires: no preventDefault
          // on these.
          for (const type of ['pointerdown', 'pointerup', 'mousedown', 'mouseup', 'touchstart', 'touchend']) {
            window.addEventListener(type, (event) => {
              if (ours(event)) event.stopImmediatePropagation();
            }, true);
          }
          window.addEventListener('click', async (event) => {
            if (!ours(event)) return;
            event.preventDefault();
            event.stopImmediatePropagation();
            if (busy) return;
            busy = true; error = null; paint();
            try { error = (await post('add')) || null; } catch (e) {}
            busy = false;
            paint();
            refresh();
          }, true);

          new MutationObserver(() => {
            if (extensionID() !== shownFor) refresh(); else paint();
          }).observe(document.documentElement, {
            subtree: true, childList: true, characterData: true,
            attributes: true, attributeFilter: ['disabled', 'aria-label'],
          });
          // "Add" becomes "Update" once the install sheet's Add is tapped,
          // which the page doesn't see.
          setInterval(() => { if (document.visibilityState === 'visible' && extensionID()) refresh(); }, 3000);
          refresh();
        })();
        """,
      // At the start: its window listeners come before the store's, which
      // run first otherwise (same phase, same target: registration order).
      injectionTime: .atDocumentStart, forMainFrameOnly: true, in: world)
  }
}

/// The script's messages: "label" answers the button's label, "add"
/// installs the page's extension and answers the error, if any.
final class WebStoreButtonHandler: NSObject, WKScriptMessageHandlerWithReply {
  weak var extensions: WebExtensions?
  init(_ extensions: WebExtensions) { self.extensions = extensions }

  @MainActor
  func userContentController(
    _ controller: WKUserContentController, didReceive message: WKScriptMessage
  ) async -> (Any?, String?) {
    guard let extensions, message.frameInfo.isMainFrame,
      message.frameInfo.securityOrigin.host == WebStoreButton.host,
      let body = message.body as? [String: Any], let op = body["op"] as? String,
      let url = body["url"] as? String, let source = ExtensionSource(url),
      case .chromeWebStore = source
    else { return (nil, nil) }
    switch op {
    case "label":
      return (WebStoreButton.label(installed: extensions.records.contains { $0.source == source }), nil)
    case "add":
      guard !extensions.fetching else { return (nil, nil) }
      await extensions.fetch(source)
      return (extensions.installError, nil)
    default:
      return (nil, nil)
    }
  }
}
