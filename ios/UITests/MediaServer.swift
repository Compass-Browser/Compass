// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Network

/// A page with a video, on a port of its own on 127.0.0.1, for the tests
/// that leave the page or the app while it plays.
///
/// `/` has a big play button, the video (Fixtures/tone.mp4, looping, with
/// sound) and a line about it:
/// `paused=… mode=… pauses=<n> heard=<n>[ pip-seen]`. `heard` counts the
/// picture-in-picture events the page got; at the first it takes the video
/// back and pauses it, as YouTube's iPhone player does. `?stop=<s>` pauses
/// the video that long after it started. `/other` is a page without one.
final class MediaServer: @unchecked Sendable {
  private let listener: NWListener
  private let queue = DispatchQueue(label: "MediaServer")
  private let video: Data
  private(set) var port: UInt16 = 0

  init() throws {
    guard let url = Bundle(for: MediaServer.self).url(forResource: "tone", withExtension: "mp4") else {
      throw CocoaError(.fileNoSuchFile)
    }
    video = try Data(contentsOf: url)
    let parameters = NWParameters.tcp
    parameters.requiredLocalEndpoint = .hostPort(host: "127.0.0.1", port: .any)
    listener = try NWListener(using: parameters)
    let ready = DispatchSemaphore(value: 0)
    listener.stateUpdateHandler = { state in
      switch state {
      case .ready, .failed: ready.signal()
      default: break
      }
    }
    listener.newConnectionHandler = { [weak self] connection in
      guard let self else { return connection.cancel() }
      connection.start(queue: queue)
      read(connection, Data())
    }
    listener.start(queue: queue)
    _ = ready.wait(timeout: .now() + 5)
    guard let port = listener.port?.rawValue, port != 0 else { throw CocoaError(.featureUnsupported) }
    self.port = port
  }

  func stop() { listener.cancel() }

  /// The app's launch arguments to open these pages, each in a tab.
  func arguments(_ paths: String...) -> [String] {
    var arguments = [
      "-OnboardingDone", "YES", "-CompassAnalyticsAsked", "YES",
      "-CompassOpenURLs", paths.map { "http://127.0.0.1:\(port)\($0)" }.joined(separator: " "),
    ]
    // No tabs of an earlier run. Never on a device: it would empty the
    // sidebar of whoever's phone it is.
    #if targetEnvironment(simulator)
      arguments += ["-CompassFreshStore", "YES"]
    #endif
    return arguments
  }

  private func read(_ connection: NWConnection, _ before: Data) {
    connection.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [weak self] data, _, done, error in
      guard let self, error == nil else { return connection.cancel() }
      let request = before + (data ?? Data())
      if let end = request.range(of: Data("\r\n\r\n".utf8)) {
        let answer = answer(String(decoding: request[..<end.lowerBound], as: UTF8.self))
        connection.send(content: answer, completion: .contentProcessed { _ in connection.cancel() })
      } else if done {
        connection.cancel()
      } else {
        read(connection, request)
      }
    }
  }

  private func answer(_ request: String) -> Data {
    let lines = request.components(separatedBy: "\r\n")
    let target = lines[0].split(separator: " ").dropFirst().first.map(String.init) ?? "/"
    switch target.prefix(while: { $0 != "?" }) {
    case "/": return response("200 OK", "text/html; charset=utf-8", Data(Self.page.utf8))
    case "/other":
      return response("200 OK", "text/html; charset=utf-8", Data("<title>Other page</title><p>Nothing plays here".utf8))
    case "/tone.mp4": break
    default: return response("404 Not Found", "text/plain", Data())
    }
    // WebKit plays video only from a server that answers ranges.
    let range = lines.first { $0.lowercased().hasPrefix("range: bytes=") }?
      .drop { $0 != "=" }.dropFirst().split(separator: "-", omittingEmptySubsequences: false).map { Int($0) }
    guard let range, let from = range.first ?? nil, from < video.count else {
      return response("200 OK", "video/mp4", video)
    }
    let to = min((range.count > 1 ? range[1] : nil) ?? video.count - 1, video.count - 1)
    guard to >= from else { return response("416 Range Not Satisfiable", "text/plain", Data()) }
    return response(
      "206 Partial Content", "video/mp4", video.subdata(in: from..<(to + 1)),
      ["Content-Range: bytes \(from)-\(to)/\(video.count)"])
  }

  private func response(_ status: String, _ type: String, _ body: Data, _ more: [String] = []) -> Data {
    let head = ["HTTP/1.1 \(status)", "Content-Type: \(type)", "Content-Length: \(body.count)",
      "Accept-Ranges: bytes", "Cache-Control: no-store", "Connection: close"] + more
    return Data((head.joined(separator: "\r\n") + "\r\n\r\n").utf8) + body
  }

  private static let page = """
    <!DOCTYPE html><meta name="viewport" content="width=device-width"><title>Video page</title>
    <style>
      body { margin: 0; font: 17px -apple-system }
      button { display: block; width: 100%; height: 45vh; font-size: 30px }
      video { width: 100%; height: 30vh; display: block; background: #000 }
    </style>
    <button id="play">Play</button><video id="video" src="/tone.mp4" loop playsinline></video><p id="line"></p>
    <script>
      const video = document.getElementById("video");
      const stop = Number(new URLSearchParams(location.search).get("stop"));
      let pauses = 0, heard = 0, seen = "";
      document.getElementById("play").onclick = () => {
        video.play();
        if (stop) setTimeout(() => video.pause(), stop * 1000);
      };
      video.addEventListener("pause", () => { pauses++; });
      for (const type of ["enterpictureinpicture", "webkitpresentationmodechanged"]) {
        video.addEventListener(type, () => {
          heard++;
          if (video.webkitPresentationMode === "picture-in-picture") {
            video.webkitSetPresentationMode("inline");
            video.pause();
          }
        });
      }
      setInterval(() => {
        if (video.webkitPresentationMode === "picture-in-picture") seen = " pip-seen";
        document.getElementById("line").textContent =
          `paused=${video.paused} mode=${video.webkitPresentationMode} pauses=${pauses} heard=${heard}${seen}`;
      }, 200);
    </script>
    """
}
