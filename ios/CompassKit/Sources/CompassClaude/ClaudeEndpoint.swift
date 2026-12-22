// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation

/// How the key goes with requests: the Claude API's `x-api-key`, or
/// `Authorization: Bearer` for gateways that want it.
public enum ClaudeAuthStyle: String, CaseIterable, Sendable {
  case apiKey = "x-api-key"
  case bearer = "bearer"
}

/// A model the picker offers.
public struct ClaudeModel: Equatable, Sendable, Identifiable {
  public var id: String
  public var displayName: String

  public init(id: String, displayName: String) {
    self.id = id
    self.displayName = displayName
  }

  /// Offered until "Test connection" lists the ones the key can use; the
  /// desktop's list (claude_page.ts).
  public static let known: [ClaudeModel] = [
    ClaudeModel(id: "claude-opus-5-5", displayName: "Claude Opus 5.5"),
    ClaudeModel(id: "claude-sonnet-5-5", displayName: "Claude Sonnet 5.5"),
    ClaudeModel(id: "claude-haiku-5-5", displayName: "Claude Haiku 5.5"),
    ClaudeModel(id: "claude-fable-5-1", displayName: "Claude Fable 5.1"),
  ]
}

/// Where requests go and how they're signed: the desktop's Endpoint
/// (browser/claude/claude_api.cc). With another provider than Anthropic
/// (docs/design/ai-providers.md) the paths, headers and errors are Chat
/// Completions' (`OpenAIChat` translates the bodies).
public struct ClaudeEndpoint: Sendable {
  public static let defaultBaseURL = URL(string: "https://api.anthropic.com")!
  public static let apiVersion = "2026-10-21"
  public static let defaultModel = "claude-opus-5-5"

  public var provider: AIProvider
  public var baseURL: URL
  public var authStyle: ClaudeAuthStyle
  public var apiKey: String
  /// The user accepted the risks of subscription tokens (Settings → Claude).
  public var allowOAuthToken: Bool
  /// OpenAI on the user's ChatGPT plan: gives the access token to send,
  /// refreshed if needed (`withToken()`); nil for a key.
  public var chatGPTToken: (@MainActor @Sendable () async -> Result<String, ChatGPTError>)?
  public var usesChatGPT: Bool { chatGPTToken != nil }

  /// OpenAI on the user's ChatGPT plan, whose tokens are for OpenAI's own
  /// API only.
  public static func chatGPT(_ token: @escaping @MainActor @Sendable () async -> Result<String, ChatGPTError>) -> Self {
    var endpoint = Self(provider: .openAI, baseURL: ChatGPTOAuth.resource, apiKey: "")
    endpoint.chatGPTToken = token
    return endpoint
  }

  /// The endpoint to make requests with: itself, or with a fresh ChatGPT
  /// token as its key; or why there's none.
  public func withToken() async -> Result<Self, ChatGPTError> {
    guard let chatGPTToken else { return .success(self) }
    return await chatGPTToken().map { token in
      var endpoint = self
      endpoint.apiKey = token
      return endpoint
    }
  }

  public init(
    provider: AIProvider = .anthropic, baseURL: URL = Self.defaultBaseURL, authStyle: ClaudeAuthStyle = .apiKey,
    apiKey: String, allowOAuthToken: Bool = false
  ) {
    self.provider = provider
    self.baseURL = baseURL
    self.authStyle = authStyle
    self.apiKey = apiKey
    self.allowOAuthToken = allowOAuthToken
  }

  /// The beta that lets the API take an OAuth token (`claude setup-token`).
  public static let oauthBeta = "oauth-2025-04-20"

  /// Whether `apiKey` is an OAuth token from `claude setup-token`
  /// (sk-ant-oat01-…), not an API key.
  public var isOAuthToken: Bool {
    provider == .anthropic && apiKey.trimmingCharacters(in: .whitespacesAndNewlines).hasPrefix("sk-ant-oat")
  }

  /// Such a token, with the risks accepted: sent as Bearer, with
  /// `oauthBeta`, whatever the style. The desktop's `UsesOAuthToken()`.
  public var usesOAuthToken: Bool { allowOAuthToken && isOAuthToken }

  /// Such a token without the risks accepted: nothing is sent, and
  /// `tokenRisksMessage` says why.
  public var needsTokenRisksAccepted: Bool { !allowOAuthToken && isOAuthToken }

  public static var tokenRisksMessage: String {
    String(
      localized: "This is a token from `claude setup-token`, which uses your Claude subscription. To use it, turn on “Accept the Risks of Subscription Tokens” in Settings → AI.",
      bundle: .module, comment: "Chat error and Settings → AI test result, for a subscription token the user hasn't accepted the risks of.")
  }

  /// The Claude API itself, not a custom endpoint (server-side fallbacks
  /// are the Claude API's).

  public var isClaudeAPI: Bool { provider == .anthropic && baseURL == Self.defaultBaseURL }

  /// The chat's path: the Messages API's, or Chat Completions'.
  public var chatPath: String {
    provider.usesResponsesAPI ? "responses" : provider.usesOpenAIFormat ? "chat/completions" : "v1/messages"
  }

  /// The model list's path.
  public var modelsPath: String { provider.usesOpenAIFormat ? "models" : "v1/models?limit=100" }

  /// A typed base URL, checked as the desktop's `ParseBaseUrl()`: empty is
  /// the Claude API; https, or http only to this device (local gateways); no
  /// query, fragment or credentials, since the key goes with every request.
  /// A path is kept, for gateways that serve the API under one.
  /// Empty is the provider's own (none for `compatible`, which needs one).
  public static func parseBaseURL(_ text: String, provider: AIProvider = .anthropic) -> URL? {
    let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
    if trimmed.isEmpty { return provider.defaultBaseURL }
    guard var components = URLComponents(string: trimmed), let scheme = components.scheme?.lowercased(),
      let host = components.host, !host.isEmpty,
      components.query == nil, components.fragment == nil, components.user == nil, components.password == nil
    else { return nil }
    let local = ["localhost", "127.0.0.1", "::1", "[::1]"].contains(host.lowercased())
    guard scheme == "https" || (scheme == "http" && local) else { return nil }
    var path = components.path
    while path.count > 1, path.hasSuffix("/") { path.removeLast() }
    if path == "/" { path = "" }
    components.path = path
    return components.url
  }

  /// `path` under the base URL ("v1/messages").
  public func url(_ path: String) -> URL {
    var base = baseURL.absoluteString
    if !base.hasSuffix("/") { base += "/" }
    return URL(string: base + path)!
  }

  /// A request with the version and key headers, and any betas.
  public func request(_ path: String, body: Data? = nil, betas: [String] = []) -> URLRequest {
    var request = URLRequest(url: url(path))
    request.httpMethod = body == nil ? "GET" : "POST"
    if provider.usesOpenAIFormat {
      // Chat Completions: a Bearer key (none for a local server without
      // one), no Anthropic headers.
      let key = apiKey.trimmingCharacters(in: .whitespacesAndNewlines)
      if !key.isEmpty { request.setValue("Bearer \(key)", forHTTPHeaderField: "Authorization") }
      if let body {
        request.httpBody = body
        request.setValue("application/json", forHTTPHeaderField: "content-type")
      }
      return request
    }
    request.setValue(Self.apiVersion, forHTTPHeaderField: "anthropic-version")
    if authStyle == .bearer || usesOAuthToken {
      request.setValue("Bearer \(apiKey)", forHTTPHeaderField: "Authorization")
    } else {
      request.setValue(apiKey, forHTTPHeaderField: "x-api-key")
    }
    var allBetas = betas
    if usesOAuthToken, !allBetas.contains(Self.oauthBeta) { allBetas.append(Self.oauthBeta) }
    if !allBetas.isEmpty { request.setValue(allBetas.joined(separator: ","), forHTTPHeaderField: "anthropic-beta") }
    if let body {
      request.httpBody = body
      request.setValue("application/json", forHTTPHeaderField: "content-type")
    }
    return request
  }

  /// What the user reads for a failed request: the API's own message, else
  /// one per status. 0 means the server couldn't be reached.
  public static func describeError(status: Int, body: Data, provider: AIProvider = .anthropic) -> String {
    if status == 0 {
      return String(localized: "Couldn't reach the server. Check the connection and the endpoint URL.", bundle: .module, comment: "AI request error (chat, Settings → AI test).")
    }
    // The ChatGPT plan's own errors say more by their code.
    if let plan = ChatGPTOAuth.planErrorMessage(JSONValue.parse(body)?["error"]?["code"]?.string) { return plan }
    if let message = JSONValue.parse(body)?["error"]?["message"]?.string, !message.isEmpty { return message }
    // Gemini's: [{"error": {…}}].
    if let message = JSONValue.parse(body)?.array?.first?["error"]?["message"]?.string, !message.isEmpty {
      return message
    }
    // A gateway's own shapes: {"message": …}, {"error": "…"}, {"detail": …}.
    if let json = JSONValue.parse(body) {
      for message in [json["message"]?.string, json["error"]?.string, json["detail"]?.string] {
        if let message, !message.isEmpty { return message }
      }
    }
    // Or plain text: kept when it's about cache breakpoints, so the chat can
    // step down (`ChatRequest.isTooManyCacheBreakpoints`).
    if let text = String(data: body.prefix(2048), encoding: .utf8), ChatRequest.isTooManyCacheBreakpoints(text) {
      return text.trimmingCharacters(in: .whitespacesAndNewlines)
    }
    switch status {
    case 401 where provider != .anthropic:
      return String(localized: "The key was refused (401). Check it.", bundle: .module, comment: "AI request error: HTTP 401 from a non-Anthropic provider.")
    case 401:
      return String(
        localized: "The key was refused (401). Check it, and the auth style. A token from `claude setup-token` may have expired: make a new one.",
        bundle: .module, comment: "AI request error: HTTP 401 from Anthropic.")
    case 403: return String(localized: "The key isn't allowed to do this (403).", bundle: .module, comment: "AI request error: HTTP 403.")
    case 404: return String(localized: "Nothing answers at that URL (404). Check the endpoint URL.", bundle: .module, comment: "AI request error: HTTP 404.")
    case 429: return String(localized: "Too many requests (429). Wait a moment and try again.", bundle: .module, comment: "AI request error: HTTP 429.")
    case 529 where provider == .anthropic:
      return String(localized: "Claude is overloaded (529). Try again in a moment.", bundle: .module, comment: "AI request error: HTTP 529 from Anthropic.")
    case 503, 529:
      return String(localized: "The server is overloaded (\(status)). Try again in a moment.", bundle: .module, comment: "AI request error: HTTP 503 or 529. The argument is the status code.")
    default: return String(localized: "The server answered with HTTP \(status).", bundle: .module, comment: "AI request error: any other HTTP status. The argument is the status code.")
    }
  }

  /// "sk-ant-…a1b2": what settings show of a saved key.
  public static func keyHint(_ key: String) -> String {
    let key = key.trimmingCharacters(in: .whitespacesAndNewlines)
    guard key.count >= 12 else { return "…" }
    return "\(key.prefix(7))…\(key.suffix(4))"
  }

  /// `GET /v1/models`' list; nil if it isn't one.
  public static func parseModels(_ data: Data, provider: AIProvider = .anthropic) -> [ClaudeModel]? {
    if provider.usesOpenAIFormat { return OpenAIChat.parseModels(data, provider: provider) }
    guard let list = JSONValue.parse(data)?["data"]?.array else { return nil }
    return list.compactMap { item in
      guard let id = item["id"]?.string, !id.isEmpty else { return nil }
      let name = item["display_name"]?.string ?? ""
      return ClaudeModel(id: id, displayName: name.isEmpty ? id : name)
    }
  }
}
