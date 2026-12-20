// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
#if canImport(FoundationNetworking)
  import FoundationNetworking
#endif

/// The reports server (the compass-reports repo, on Cloudflare): the daily
/// ping, feedback and crash reports. Requests go through an ephemeral
/// session: no cookies, no cache, no credentials, nothing kept between them.
public struct ReportsServer: Sendable {
  public static let releaseURL = URL(string: "https://metrics.compassbrowser.org")!
  public static let stagingURL = URL(string: "https://metrics-staging.compassbrowser.org")!

  /// A screenshot's limit, the server's.
  public static let maxScreenshot = 4 * 1024 * 1024
  /// A MetricKit diagnostic's limit, the server's.
  public static let maxDump = 1024 * 1024

  public let baseURL: URL
  private let session: URLSession

  public init(baseURL: URL, session: URLSession = ReportsServer.makeSession()) {
    self.baseURL = baseURL
    self.session = session
  }

  /// Release builds use metrics.compassbrowser.org, debug builds the
  /// staging server; `override` (a debug launch argument) any other.
  public static func url(debug: Bool, override: String?) -> URL {
    if let override, let url = URL(string: override), url.scheme == "https" || url.scheme == "http", url.host != nil {
      return url
    }
    return debug ? stagingURL : releaseURL
  }

  public static func makeSession() -> URLSession {
    let config = URLSessionConfiguration.ephemeral
    config.httpCookieStorage = nil
    config.httpShouldSetCookies = false
    config.httpCookieAcceptPolicy = .never
    config.urlCache = nil
    config.urlCredentialStorage = nil
    config.requestCachePolicy = .reloadIgnoringLocalAndRemoteCacheData
    config.timeoutIntervalForRequest = 30
    config.timeoutIntervalForResource = 120
    // Not the default one, which names the build and the Darwin version.
    config.httpAdditionalHeaders = ["User-Agent": "Compass"]
    return URLSession(configuration: config)
  }

  public enum Failure: Error, Equatable {
    /// No connection, or the server didn't answer.
    case network
    /// The server answered with this status.
    case status(Int)
    /// The challenge couldn't be read or solved.
    case challenge
  }

  // MARK: Ping

  /// POST /v1/ping. True on a 2xx.
  public func sendPing(_ body: Data) async -> Bool {
    var request = request("/v1/ping", method: "POST")
    request.setValue("application/json", forHTTPHeaderField: "Content-Type")
    request.httpBody = body
    return (try? await send(request)) != nil
  }

  // MARK: Feedback and crashes

  /// POST /v1/feedback: the report, and the screenshot the user added.
  public func sendFeedback(_ report: Data, screenshot: (data: Data, mimeType: String)?) async throws(Failure) {
    var parts = [Multipart.Part(name: "report", contentType: "application/json", data: report)]
    if let screenshot {
      let ext = screenshot.mimeType == "image/png" ? "png" : "jpg"
      parts.append(.init(name: "screenshot", filename: "screenshot.\(ext)", contentType: screenshot.mimeType, data: screenshot.data))
    }
    try await sendSolved("/v1/feedback", parts)
  }

  /// POST /v1/crash: the report and MetricKit's diagnostic.
  public func sendCrash(_ report: Data, dump: Data) async throws(Failure) {
    try await sendSolved(
      "/v1/crash",
      [
        .init(name: "report", contentType: "application/json", data: report),
        .init(name: "dump", filename: "diagnostic.json", contentType: "application/json", data: dump),
      ])
  }

  /// A new challenge, solved, then the multipart body with its headers.
  private func sendSolved(_ path: String, _ parts: [Multipart.Part]) async throws(Failure) {
    let challenge = try await challenge()
    guard let nonce = await ProofOfWork.solve(challenge: challenge.challenge, bits: challenge.bits) else {
      throw .challenge
    }
    let multipart = Multipart(parts: parts)
    var request = request(path, method: "POST")
    request.setValue(multipart.contentType, forHTTPHeaderField: "Content-Type")
    request.setValue(challenge.challenge, forHTTPHeaderField: "Compass-Challenge")
    request.setValue(String(nonce), forHTTPHeaderField: "Compass-Nonce")
    request.httpBody = multipart.body
    _ = try await send(request)
  }

  public struct Challenge: Decodable, Equatable, Sendable {
    public var challenge: String
    public var bits: Int
  }

  /// GET /v1/challenge: single use, valid for 15 minutes.
  public func challenge() async throws(Failure) -> Challenge {
    let data = try await send(request("/v1/challenge", method: "GET"))
    guard let challenge = try? JSONDecoder().decode(Challenge.self, from: data) else { throw .challenge }
    return challenge
  }

  // MARK: Requests

  private func request(_ path: String, method: String) -> URLRequest {
    var request = URLRequest(url: baseURL.appendingPathComponent(String(path.dropFirst())))
    request.httpMethod = method
    request.httpShouldHandleCookies = false
    request.cachePolicy = .reloadIgnoringLocalAndRemoteCacheData
    return request
  }

  private func send(_ request: URLRequest) async throws(Failure) -> Data {
    let data: Data
    let response: URLResponse
    do {
      (data, response) = try await session.data(for: request)
    } catch {
      throw .network
    }
    let status = (response as? HTTPURLResponse)?.statusCode ?? 0
    guard (200..<300).contains(status) else { throw .status(status) }
    return data
  }
}

/// A multipart/form-data body: only the parts given, in order.
public struct Multipart: Sendable {
  public struct Part: Sendable {
    public var name: String
    public var filename: String?
    public var contentType: String
    public var data: Data

    public init(name: String, filename: String? = nil, contentType: String, data: Data) {
      self.name = name
      self.filename = filename
      self.contentType = contentType
      self.data = data
    }
  }

  public let boundary: String
  public let parts: [Part]

  /// A boundary of its own each time (random, not tied to anything).
  public init(parts: [Part], boundary: String = "CompassBoundary" + UUID().uuidString.replacingOccurrences(of: "-", with: "")) {
    self.parts = parts
    self.boundary = boundary
  }

  public var contentType: String { "multipart/form-data; boundary=\(boundary)" }

  public var body: Data {
    var body = Data()
    for part in parts {
      var disposition = "form-data; name=\"\(part.name)\""
      if let filename = part.filename { disposition += "; filename=\"\(filename)\"" }
      body.append(Data("--\(boundary)\r\nContent-Disposition: \(disposition)\r\nContent-Type: \(part.contentType)\r\n\r\n".utf8))
      body.append(part.data)
      body.append(Data("\r\n".utf8))
    }
    body.append(Data("--\(boundary)--\r\n".utf8))
    return body
  }
}
