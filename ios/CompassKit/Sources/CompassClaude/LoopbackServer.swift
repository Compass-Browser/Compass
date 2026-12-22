// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Network

/// Listens on 127.0.0.1 for one sign-in's redirect (`ChatGPTAccount`): each
/// GET's target goes to `onRequest`, which answers it with a page (nil: not
/// found). Local connections only.
final class LoopbackServer: @unchecked Sendable {
  typealias Handler = @Sendable (_ target: String) async -> String?

  private static let maxHead = 32 * 1024

  private let queue = DispatchQueue(label: "org.compassbrowser.chatgpt-sign-in")
  private let onRequest: Handler
  private var listener: NWListener?

  init(onRequest: @escaping Handler) { self.onRequest = onRequest }

  /// Listens on `port`, or any free one (0); the port, or nil if it can't.
  /// A listener before it stops.
  func start(port: UInt16) async -> UInt16? {
    stop()
    let parameters = NWParameters.tcp
    // Bound to the loopback address, so only this device reaches it.
    // `acceptLocalOnly` would drop those connections too in the simulator.
    parameters.allowLocalEndpointReuse = true
    parameters.requiredLocalEndpoint = .hostPort(
      host: "127.0.0.1", port: port == 0 ? .any : NWEndpoint.Port(rawValue: port)!)
    guard let listener = try? NWListener(using: parameters) else { return nil }
    listener.newConnectionHandler = { [weak self] in self?.accept($0) }
    queue.sync { self.listener = listener }
    return await withCheckedContinuation { continuation in
      // On `queue`, once.
      final class Once: @unchecked Sendable { var done = false }
      let once = Once()
      listener.stateUpdateHandler = { state in
        guard !once.done else { return }
        switch state {
        case .ready:
          once.done = true
          continuation.resume(returning: listener.port?.rawValue)
        case .failed, .waiting, .cancelled:
          once.done = true
          listener.cancel()
          continuation.resume(returning: nil)
        default:
          break
        }
      }
      listener.start(queue: queue)
    }
  }

  /// No more connections; those being answered finish.
  func stop() {
    queue.sync {
      listener?.cancel()
      listener = nil
    }
  }

  private func accept(_ connection: NWConnection) {
    connection.start(queue: queue)
    read(connection, head: Data())
  }

  private func read(_ connection: NWConnection, head: Data) {
    connection.receive(minimumIncompleteLength: 1, maximumLength: 8192) { [weak self] data, _, complete, error in
      guard let self else { return connection.cancel() }
      let head = head + (data ?? Data())
      if head.range(of: Data("\r\n\r\n".utf8)) != nil {
        self.answer(connection, head: head)
      } else if complete || error != nil || head.count > Self.maxHead {
        connection.cancel()
      } else {
        self.read(connection, head: head)
      }
    }
  }

  private func answer(_ connection: NWConnection, head: Data) {
    let line = String(decoding: head.prefix { $0 != 13 }, as: UTF8.self).split(separator: " ")
    guard line.count == 3, line[0] == "GET" else { return send(connection, page: nil) }
    let target = String(line[1])
    Task { [onRequest] in self.send(connection, page: await onRequest(target)) }
  }

  private func send(_ connection: NWConnection, page: String?) {
    let body = Data((page ?? "").utf8)
    let head = """
      HTTP/1.1 \(page == nil ? "404 Not Found" : "200 OK")\r
      Content-Type: text/html; charset=utf-8\r
      Content-Length: \(body.count)\r
      Cache-Control: no-store\r
      Connection: close\r
      \r

      """
    connection.send(
      content: Data(head.utf8) + body, contentContext: .finalMessage, isComplete: true,
      completion: .contentProcessed { _ in connection.cancel() })
  }
}
