// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CryptoKit
import Foundation

/// What went wrong with a ChatGPT sign-in or its tokens, for the user.
public struct ChatGPTError: Error, Equatable, Sendable {
  public let message: String
  public init(_ message: String) { self.message = message }
}

/// Sign in with ChatGPT, the open-source ("direct") flow: OAuth 2 with PKCE
/// against auth.openai.com, a loopback redirect, and the user's ChatGPT plan
/// paying for the OpenAI provider's requests (docs/design/ai-providers.md,
/// "Sign in with ChatGPT"). What's here is the protocol, without I/O, the
/// desktop's chatgpt_oauth.cc; the rest is `ChatGPTAccount`'s.
public enum ChatGPTOAuth {
  static let issuer = "https://auth.openai.com"
  /// What the tokens are for, and where the requests go.
  public static let resource = URL(string: "https://api.openai.com/v1")!
  /// The identity scopes, then the plan's.
  static let scopes = "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct"
  /// The scope without which a sign-in can't use the plan.
  static let planScope = "chatgpt.tokens.use.direct"
  /// The client_id of a first sign-in, which registers Compass for the
  /// account and gets it its own (oaiapp_…). Never stored or exchanged.
  static let dynamicClientID = "dynamic_agent_client"
  /// What the consent screen calls Compass.
  static let agentName = "Compass"
  /// The loopback redirect's path: only its port may change.
  static let callbackPath = "/auth/callback"
  static let preferredPort: UInt16 = 1455
  /// Refreshed this long before it expires.
  static let refreshMargin: TimeInterval = 120
  /// The ID token's expiry may be off by this much.
  static let clockLeeway: TimeInterval = 30
  /// Where the user sees and caps what apps use of their plan.
  static let usageURL = "https://chatgpt.com/settings/usage"

  /// Where the sign-in happens: OpenAI's, or a test's server.
  public struct Server: Sendable {
    public var authorize: URL
    public var token: URL
    /// Names the revocation endpoint.
    public var discovery: URL

    public init(authorize: URL, token: URL, discovery: URL) {
      self.authorize = authorize
      self.token = token
      self.discovery = discovery
    }

    public static let openAI = Server(
      authorize: URL(string: "https://auth.openai.com/api/accounts/authorize")!,
      token: URL(string: "https://auth.openai.com/api/accounts/oauth/token")!,
      discovery: URL(string: "https://auth.openai.com/.well-known/openid-configuration")!)
  }

  // MARK: Values

  /// A random value for state, nonce and the PKCE verifier: 32 bytes,
  /// base64url without padding.
  static func randomToken() -> String {
    var generator = SystemRandomNumberGenerator()
    return base64URL(Data((0..<32).map { _ in UInt8.random(in: .min ... .max, using: &generator) }))
  }

  /// The PKCE challenge: base64url(SHA-256), no padding.
  static func codeChallenge(_ verifier: String) -> String {
    base64URL(Data(SHA256.hash(data: Data(verifier.utf8))))
  }

  /// A new install's ext_agent_host_id. Opaque, nothing about the user.
  static func newHostID() -> String { "urn:uuid:" + UUID().uuidString.lowercased() }

  static func redirectURI(port: UInt16) -> String { "http://127.0.0.1:\(port)\(callbackPath)" }

  private static func base64URL(_ data: Data) -> String {
    data.base64EncodedString().replacingOccurrences(of: "+", with: "-")
      .replacingOccurrences(of: "/", with: "_").replacingOccurrences(of: "=", with: "")
  }

  private static func decodeBase64URL(_ text: Substring) -> Data? {
    var text = text.replacingOccurrences(of: "-", with: "+").replacingOccurrences(of: "_", with: "/")
    while text.count % 4 != 0 { text += "=" }
    return Data(base64Encoded: text)
  }

  /// "a=b&c=d", each value escaped (only the unreserved characters stay).
  private static func encode(_ fields: [(String, String)]) -> String {
    var allowed = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")
    allowed.insert(charactersIn: "-._~")
    return fields.map { "\($0.0)=\($0.1.addingPercentEncoding(withAllowedCharacters: allowed) ?? "")" }
      .joined(separator: "&")
  }

  // MARK: The authorize page

  struct AuthorizeParams {
    /// The client Compass was registered as; empty for a first sign-in,
    /// which registers it.
    var clientID = ""
    var redirectURI = ""
    var state = ""
    var nonce = ""
    var codeChallenge = ""
    var hostID = ""
    /// Signing in again only, both optional.
    var idTokenHint = ""
    var loginHint = ""
  }

  static func authorizeURL(_ params: AuthorizeParams, at page: URL = Server.openAI.authorize) -> URL {
    let first = params.clientID.isEmpty
    var query = [
      ("response_type", "code"),
      ("client_id", first ? dynamicClientID : params.clientID),
      ("redirect_uri", params.redirectURI),
      ("scope", scopes),
      ("resource", resource.absoluteString),
      ("state", params.state),
      ("nonce", params.nonce),
      ("code_challenge", params.codeChallenge),
      ("code_challenge_method", "S256"),
      ("ext_agent_host_id", params.hostID),
    ]
    if first {
      // Only when registering: the name the user approves (and may edit).
      query.append(("agent_name_hint", agentName))
    } else {
      if !params.idTokenHint.isEmpty { query.append(("id_token_hint", params.idTokenHint)) }
      if !params.loginHint.isEmpty { query.append(("login_hint", params.loginHint)) }
    }
    return URL(string: page.absoluteString + "?" + encode(query))!
  }

  /// What the redirect brought back.
  struct Callback: Equatable {
    var code = ""
    var state = ""
    /// The client Compass is registered as: always on a first sign-in,
    /// maybe on later ones.
    var clientID = ""
    /// "access_denied" when the user declined; empty without an error.
    var error = ""
    var errorDescription = ""
  }

  /// A request target's ("/auth/callback?code=…"); nil for another path.
  static func parseCallback(target: String) -> Callback? {
    let parts = target.split(separator: "?", maxSplits: 1, omittingEmptySubsequences: false)
    guard parts.first.map(String.init) == callbackPath else { return nil }
    var callback = Callback()
    for field in parts.dropFirst().first?.split(separator: "&") ?? [] {
      let pair = field.split(separator: "=", maxSplits: 1, omittingEmptySubsequences: false)
      guard pair.count == 2 else { continue }
      let raw = pair[1].replacingOccurrences(of: "+", with: " ")
      let value = raw.removingPercentEncoding ?? raw
      switch pair[0] {
      case "code": callback.code = value
      case "state": callback.state = value
      case "client_id": callback.clientID = value
      case "error": callback.error = value
      case "error_description": callback.errorDescription = value
      default: break
      }
    }
    return callback
  }

  /// The client the code is exchanged with, given the one Compass had
  /// (empty for a first sign-in).
  static func client(saved: String, callback: Callback) -> Result<String, ChatGPTError> {
    if saved.isEmpty {
      if callback.clientID.isEmpty || callback.clientID == dynamicClientID {
        return .failure(ChatGPTError(String(localized: "ChatGPT didn't finish registering Compass. Try signing in again.", bundle: .module, comment: "Error signing in with ChatGPT: Compass's app registration didn't finish.")))
      }
      return .success(callback.clientID)
    }
    // One registration per account and device: never replaced by another.
    if !callback.clientID.isEmpty, callback.clientID != saved {
      return .failure(ChatGPTError(String(localized: "ChatGPT answered for another registration than Compass's. Try signing in again.", bundle: .module, comment: "Error signing in with ChatGPT: the reply was for another app registration.")))
    }
    return .success(saved)
  }

  // MARK: The token endpoint

  static func codeExchangeBody(clientID: String, code: String, verifier: String, redirectURI: String) -> String {
    encode([
      ("grant_type", "authorization_code"), ("client_id", clientID), ("code", code), ("code_verifier", verifier),
      ("redirect_uri", redirectURI), ("resource", resource.absoluteString),
    ])
  }

  /// No scope: the grant stays as it was.
  static func refreshBody(clientID: String, refreshToken: String) -> String {
    encode([
      ("grant_type", "refresh_token"), ("client_id", clientID), ("refresh_token", refreshToken),
      ("resource", resource.absoluteString),
    ])
  }

  static func revokeBody(clientID: String, refreshToken: String) -> String {
    encode([("token", refreshToken), ("token_type_hint", "refresh_token"), ("client_id", clientID)])
  }

  struct TokenReply: Equatable {
    var accessToken = ""
    /// Each reply's replaces the one before (they rotate).
    var refreshToken = ""
    var idToken = ""
    var expiresIn: TimeInterval = 0
    var scope = ""
  }

  struct TokenError: Error, Equatable {
    /// The OAuth error ("invalid_grant"); empty for a network failure.
    var code = ""
    var message = ""
    /// The sign-in is over: sign in again. Not for a network or server
    /// failure, which keeps the tokens.
    var needsSignIn = false
  }

  /// Refresh errors after which the refresh token is no good.
  private static let endsSignIn: Set<String> = [
    "invalid_grant", "invalid_refresh_token", "token_expired", "refresh_token_expired",
    "refresh_token_invalidated", "refresh_token_reused",
  ]

  /// The reply to a code exchange or a refresh. Status 0 is a network error.
  static func parseTokenReply(status: Int, body: Data) -> Result<TokenReply, TokenError> {
    let json = JSONValue.parse(body)
    if status == 200, let token = json?["access_token"]?.string, !token.isEmpty {
      return .success(
        TokenReply(
          accessToken: token, refreshToken: json?["refresh_token"]?.string ?? "",
          idToken: json?["id_token"]?.string ?? "", expiresIn: json?["expires_in"]?.number ?? 0,
          scope: json?["scope"]?.string ?? ""))
    }
    var error = TokenError()
    if status == 0 {
      error.message = String(localized: "Couldn't reach ChatGPT. Check the connection.", bundle: .module, comment: "Error: ChatGPT's servers couldn't be reached.")
      return .failure(error)
    }
    error.code = json?["error"]?.string ?? json?["error"]?["code"]?.string ?? ""
    error.message = json?["error"]?["message"]?.string ?? json?["error_description"]?.string ?? ""
    if endsSignIn.contains(error.code) {
      error.needsSignIn = true
      error.message = String(localized: "Your ChatGPT sign-in has ended. Sign in again.", bundle: .module, comment: "Error: the ChatGPT sign-in expired or was revoked.")
    } else if error.code == "invalid_client" {
      error.needsSignIn = true
      error.message = String(localized: "ChatGPT doesn't know Compass's registration any more. Sign in again.", bundle: .module, comment: "Error: ChatGPT no longer knows Compass's app registration.")
    } else if status >= 500 {
      error.message = String(localized: "ChatGPT's sign-in is unavailable right now. Try again in a moment.", bundle: .module, comment: "Error: ChatGPT's sign-in service is down.")
    } else if error.message.isEmpty {
      error.message = refused("HTTP \(status)")
    }
    return .failure(error)
  }

  static func refused(_ why: String) -> String {
    String(localized: "ChatGPT refused the sign-in (\(why)).", bundle: .module, comment: "Error signing in with ChatGPT. The argument is a technical error code, like server_error or HTTP 400.")
  }

  static func hasPlanScope(_ scope: String) -> Bool { scope.split(separator: " ").contains { $0 == planScope } }

  /// What Compass reads from the ID token: who signed in.
  struct Claims: Equatable {
    var subject: String
    var email: String
  }

  /// The ID token's claims, checked: issuer, audience, nonce, expiry and a
  /// subject. Not its signature: it came straight from the token endpoint
  /// over TLS, which OpenID Connect Core (3.1.3.7) allows instead, and it
  /// only names the account.
  static func checkIDToken(_ token: String, clientID: String, nonce: String, now: Date) -> Result<Claims, ChatGPTError> {
    let parts = token.split(separator: ".", omittingEmptySubsequences: false)
    guard parts.count == 3, let claims = decodeBase64URL(parts[1]).flatMap({ JSONValue.parse($0) }) else {
      return .failure(ChatGPTError(String(localized: "ChatGPT's sign-in reply couldn't be read.", bundle: .module, comment: "Error signing in with ChatGPT.")))
    }
    let audience = claims["aud"]?.string.map { [$0] } ?? claims["aud"]?.array?.compactMap(\.string) ?? []
    guard claims["iss"]?.string == issuer, audience.contains(clientID), claims["nonce"]?.string == nonce else {
      return .failure(ChatGPTError(String(localized: "ChatGPT's sign-in reply wasn't for this sign-in. Try again.", bundle: .module, comment: "Error signing in with ChatGPT.")))
    }
    guard let expiry = claims["exp"]?.number, Date(timeIntervalSince1970: expiry + clockLeeway) >= now else {
      return .failure(ChatGPTError(String(localized: "ChatGPT's sign-in reply has expired. Check this device's clock, then try again.", bundle: .module, comment: "Error signing in with ChatGPT.")))
    }
    guard let subject = claims["sub"]?.string, !subject.isEmpty else {
      return .failure(ChatGPTError(String(localized: "ChatGPT's sign-in reply couldn't be read.", bundle: .module, comment: "Error signing in with ChatGPT.")))
    }
    return .success(Claims(subject: subject, email: claims["email"]?.string ?? ""))
  }

  /// A signed-in account's tokens, as stored in the Keychain.
  struct Session: Codable, Equatable {
    var clientID: String
    var accessToken = ""
    var refreshToken = ""
    var idToken = ""
    var expiresAt = Date.distantPast
    var scope = ""
    var email = ""
    var subject = ""

    /// A reply replaces the tokens, the expiry and the scope together; one
    /// without a refresh token keeps the one before.
    mutating func apply(_ reply: TokenReply, now: Date) {
      accessToken = reply.accessToken
      if !reply.refreshToken.isEmpty { refreshToken = reply.refreshToken }
      if !reply.idToken.isEmpty { idToken = reply.idToken }
      // Without expires_in, an hour (what the docs give).
      expiresAt = now.addingTimeInterval(reply.expiresIn > 0 ? reply.expiresIn : 3600)
      if !reply.scope.isEmpty { scope = reply.scope }
    }

    func isFresh(_ now: Date) -> Bool { !accessToken.isEmpty && now.addingTimeInterval(refreshMargin) < expiresAt }
  }

  /// The revocation endpoint in the discovery document: only one on the
  /// same server, over TLS (the refresh token goes there).
  static func revocationEndpoint(_ discovery: Data, server: URL) -> URL? {
    guard let url = JSONValue.parse(discovery)?["revocation_endpoint"]?.string.flatMap(URL.init(string:)),
      url.scheme == server.scheme, url.host == server.host, url.port == server.port
    else { return nil }
    return url
  }

  // MARK: What the user reads

  /// What a Responses error code about the plan means; nil for any other
  /// code. Plan errors never fall back to another way of paying.
  static func planErrorMessage(_ code: String?) -> String? {
    switch code {
    case "subscription_sharing_usage_limit_exceeded":
      return String(localized: "You've reached your ChatGPT plan's usage limit (or the limit you set for Compass). See \(usageURL), or use an API key instead.", bundle: .module, comment: "Error in the chat: the user's ChatGPT plan reached its usage limit. The argument is the page showing usage.")
    case "subscription_sharing_user_not_eligible":
      return String(localized: "Your ChatGPT plan can't be used in other apps. Use an OpenAI API key instead.", bundle: .module, comment: "Error in the chat: the user's ChatGPT plan can't be used outside ChatGPT.")
    case "subscription_sharing_usage_unavailable", "subscription_sharing_user_unavailable":
      return String(localized: "ChatGPT plan usage is unavailable right now. Try again in a moment.", bundle: .module, comment: "Error in the chat: ChatGPT plan usage is temporarily unavailable.")
    case "subscription_sharing_invalid_user":
      return String(localized: "ChatGPT didn't accept your sign-in. If you disconnected Compass in ChatGPT's settings, sign in again.", bundle: .module, comment: "Error in the chat: ChatGPT didn't accept the sign-in.")
    case "subscription_sharing_unsupported_capability":
      return String(localized: "This request uses something your ChatGPT plan doesn't support here. Try another model, or an API key.", bundle: .module, comment: "Error in the chat: the request uses a feature the ChatGPT plan doesn't support.")
    case "subscription_sharing_route_not_supported", "chatpass_v2_scope_not_authorized",
      "chatpass_v2_invalid_authorization_context":
      return String(localized: "ChatGPT refused the request (\(code ?? "")). Try signing in with ChatGPT again.", bundle: .module, comment: "Error in the chat: ChatGPT refused the request. The argument is a technical error code.")
    default:
      return nil
    }
  }

  /// The page the redirect shows, until the sign-in's sheet closes.
  static func callbackPage(ok: Bool, message: String) -> String {
    let title =
      ok
      ? String(localized: "You're signed in", bundle: .module, comment: "Heading of the page ChatGPT's sign-in returns to, after signing in.")
      : String(localized: "Sign-in didn't work", bundle: .module, comment: "Heading of the page ChatGPT's sign-in returns to, when signing in failed.")
    let text = message.replacingOccurrences(of: "&", with: "&amp;").replacingOccurrences(of: "<", with: "&lt;")
      .replacingOccurrences(of: ">", with: "&gt;")
    return """
      <!doctype html><html><head><meta charset="utf-8">\
      <meta name="viewport" content="width=device-width"><title>\(title)</title>\
      <style>:root{color-scheme:light dark}body{font:17px/1.5 system-ui,sans-serif;max-width:32em;\
      margin:20vh auto;padding:0 16px;text-align:center}h1{font-size:22px;font-weight:600}</style>\
      </head><body><h1>\(title)</h1><p>\(text)</p></body></html>
      """
  }
}
