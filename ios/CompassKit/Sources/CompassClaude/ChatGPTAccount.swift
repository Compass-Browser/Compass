// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Observation

/// This device's ChatGPT sign-in (docs/design/ai-providers.md, "Sign in with
/// ChatGPT"), as the desktop's ChatGPTAccount: signs in through a web page
/// and a loopback redirect, keeps the tokens in the Keychain, and hands out a
/// fresh access token, refreshing it when it's close to expiring. While
/// signed in, the OpenAI provider uses it instead of the key.
@MainActor
@Observable
public final class ChatGPTAccount {
  /// Where the secrets are kept (the app's Keychain). `write` nil deletes;
  /// it says whether it was kept.
  public struct Store {
    let read: (String) -> Data?
    let write: (Data?, String) -> Bool

    public init(read: @escaping (String) -> Data?, write: @escaping (Data?, String) -> Bool) {
      self.read = read
      self.write = write
    }
  }

  static let sessionKey = "chatgpt-session"
  /// The client Compass is registered as, kept after signing out.
  static let clientKey = "chatgpt-client-id"
  static let hostKey = "chatgpt-host-id"

  public private(set) var isSignedIn = false
  /// Who's signed in; empty if ChatGPT didn't say.
  public private(set) var email = ""
  /// Signing in: its page is open.
  public private(set) var isSigningIn = false
  /// Why the sign-in ended by itself (the refresh was refused), until the
  /// next one.
  public private(set) var endedReason: String?

  private let store: Store
  private let server: ChatGPTOAuth.Server
  private let transport: ClaudeQuick.Transport
  @ObservationIgnored var now: () -> Date = Date.init
  /// How long the user has, and how long the last page stays reachable.
  @ObservationIgnored var signInTimeout: Duration = .seconds(600)
  @ObservationIgnored var preferredPort = ChatGPTOAuth.preferredPort

  @ObservationIgnored private var session: ChatGPTOAuth.Session? {
    didSet {
      isSignedIn = session != nil
      email = session?.email ?? ""
    }
  }
  @ObservationIgnored private var pending: Pending?
  /// The refresh under way: every request waits for the same one.
  @ObservationIgnored private var refreshing: Task<Result<String, ChatGPTError>, Never>?
  /// Bumped by each sign-in and sign-out: they win over an older refresh.
  @ObservationIgnored private var generation = 0

  private final class Pending {
    let state = ChatGPTOAuth.randomToken()
    let nonce = ChatGPTOAuth.randomToken()
    let verifier = ChatGPTOAuth.randomToken()
    let savedClientID: String
    var port: UInt16 = 0
    var server: LoopbackServer?
    /// The redirect came: ChatGPT answered.
    var answered = false
    var timeout: Task<Void, Never>?
    var done: CheckedContinuation<String?, Never>?

    init(savedClientID: String) { self.savedClientID = savedClientID }
  }

  public init(
    store: Store, server: ChatGPTOAuth.Server = .openAI, transport: @escaping ClaudeQuick.Transport = ClaudeQuick.urlSession
  ) {
    self.store = store
    self.server = server
    self.transport = transport
    session = store.read(Self.sessionKey).flatMap { try? JSONDecoder().decode(ChatGPTOAuth.Session.self, from: $0) }
    // didSet doesn't run in init.
    isSignedIn = session != nil
    email = session?.email ?? ""
  }

  private func text(_ key: String) -> String { store.read(key).map { String(decoding: $0, as: UTF8.self) } ?? "" }

  private func forgetRegistration(_ clientID: String) {
    if text(Self.clientKey) == clientID { _ = store.write(nil, Self.clientKey) }
  }

  // MARK: Signing in

  /// Signs in: `open` shows the page, which stays up until this returns.
  /// nil once signed in, else why not, for the user (empty: canceled). One
  /// at a time: another starts over.
  public func signIn(open: (URL) -> Void) async -> String? {
    cancelSignIn()
    // Made once, before the first sign-in, and kept.
    if text(Self.hostKey).isEmpty { _ = store.write(Data(ChatGPTOAuth.newHostID().utf8), Self.hostKey) }
    let pending = Pending(savedClientID: text(Self.clientKey))
    self.pending = pending
    isSigningIn = true
    let state = pending.state
    let listener = LoopbackServer { [weak self] target in
      guard let callback = ChatGPTOAuth.parseCallback(target: target) else { return nil }
      return await self?.answer(callback, state: state)
    }
    pending.server = listener
    var port = await listener.start(port: preferredPort)
    if port == nil { port = await listener.start(port: 0) }
    guard self.pending === pending else {
      // Canceled, or started over, meanwhile.
      listener.stop()
      return ""
    }
    guard let port, port != 0 else {
      finish(pending, error: nil)
      return String(localized: "Compass couldn't listen for ChatGPT's answer on this device.", bundle: .module, comment: "Error signing in with ChatGPT: Compass couldn't open a local port for the sign-in reply.")
    }
    pending.port = port
    var params = ChatGPTOAuth.AuthorizeParams()
    params.clientID = pending.savedClientID
    params.redirectURI = ChatGPTOAuth.redirectURI(port: port)
    params.state = pending.state
    params.nonce = pending.nonce
    params.codeChallenge = ChatGPTOAuth.codeChallenge(pending.verifier)
    params.hostID = text(Self.hostKey)
    // Signing in again while signed in: the same account, no selector.
    params.idTokenHint = session?.idToken ?? ""
    params.loginHint = session?.email ?? ""
    let url = ChatGPTOAuth.authorizeURL(params, at: server.authorize)
    pending.timeout = Task { [weak self, signInTimeout] in
      try? await Task.sleep(for: signInTimeout)
      guard !Task.isCancelled else { return }
      self?.finish(
        pending,
        error: String(localized: "The sign-in timed out. Try again.", bundle: .module, comment: "Error when signing in with a ChatGPT account in Settings."))
    }
    return await withCheckedContinuation { continuation in
      pending.done = continuation
      open(url)
    }
  }

  /// The user closed the page, or starts over.
  public func cancelSignIn() {
    if let pending { finish(pending, error: "") }
  }

  /// Back in the app: the system may have closed the listener while Compass
  /// was in the background (the user went for a code in their mail), so it
  /// opens again on the same port.
  public func resumeSignIn() async {
    guard let pending, pending.port != 0, !pending.answered else { return }
    _ = await pending.server?.start(port: pending.port)
  }

  /// The redirect's page, once the sign-in is done.
  private func answer(_ callback: ChatGPTOAuth.Callback, state: String) async -> String {
    guard let pending, pending.state == state, callback.state == state, !pending.answered else {
      return ChatGPTOAuth.callbackPage(
        ok: false,
        message: String(localized: "This page isn't from Compass's current sign-in. Go back to Compass and try again.", bundle: .module, comment: "Shown on the page ChatGPT's sign-in returns to, when it's from an old sign-in attempt."))
    }
    pending.answered = true
    let error = await exchange(callback, pending)
    finish(pending, error: error)
    return ChatGPTOAuth.callbackPage(
      ok: error == nil,
      message: error
        ?? String(localized: "Compass can now use your ChatGPT plan.", bundle: .module, comment: "Shown on the page ChatGPT's sign-in returns to, after signing in."))
  }

  /// The code for tokens, checked and kept; nil, or what went wrong.
  private func exchange(_ callback: ChatGPTOAuth.Callback, _ pending: Pending) async -> String? {
    if callback.error == "access_denied" {
      return String(localized: "You didn't allow Compass to use ChatGPT.", bundle: .module, comment: "Error signing in with ChatGPT: the user denied access.")
    }
    if !callback.error.isEmpty {
      return callback.errorDescription.isEmpty ? ChatGPTOAuth.refused(callback.error) : callback.errorDescription
    }
    if callback.code.isEmpty {
      return String(localized: "ChatGPT's answer had no sign-in code. Try again.", bundle: .module, comment: "Error signing in with ChatGPT: its reply had no authorization code.")
    }
    let clientID: String
    switch ChatGPTOAuth.client(saved: pending.savedClientID, callback: callback) {
    case .success(let id): clientID = id
    case .failure(let error):
      forgetRegistration(pending.savedClientID)
      return error.message
    }
    // Registered: kept from now on, whatever happens next.
    if pending.savedClientID.isEmpty { _ = store.write(Data(clientID.utf8), Self.clientKey) }
    let (body, status) = await post(
      server.token,
      ChatGPTOAuth.codeExchangeBody(
        clientID: clientID, code: callback.code, verifier: pending.verifier,
        redirectURI: ChatGPTOAuth.redirectURI(port: pending.port)))
    // Canceled meanwhile.
    guard self.pending === pending else { return "" }
    let reply: ChatGPTOAuth.TokenReply
    switch ChatGPTOAuth.parseTokenReply(status: status, body: body) {
    case .success(let value): reply = value
    case .failure(let error):
      if error.code == "invalid_client" { forgetRegistration(clientID) }
      return error.code == "invalid_grant"
        ? String(localized: "The sign-in code was refused. Try again.", bundle: .module, comment: "Error signing in with ChatGPT: the authorization code was refused.")
        : error.message
    }
    let claims: ChatGPTOAuth.Claims
    switch ChatGPTOAuth.checkIDToken(reply.idToken, clientID: clientID, nonce: pending.nonce, now: now()) {
    case .success(let value): claims = value
    case .failure(let error): return error.message
    }
    guard ChatGPTOAuth.hasPlanScope(reply.scope) else {
      return String(localized: "ChatGPT signed you in, but didn't let Compass use your plan. Sign in again and allow it, or check that your plan includes using it in other apps.", bundle: .module, comment: "Error signing in with ChatGPT: the user's ChatGPT plan can't be used by Compass.")
    }
    guard !reply.refreshToken.isEmpty else {
      return String(localized: "ChatGPT didn't give Compass a lasting sign-in. Try again.", bundle: .module, comment: "Error signing in with ChatGPT: no long-lived sign-in came back.")
    }
    var session = ChatGPTOAuth.Session(clientID: clientID, email: claims.email, subject: claims.subject)
    session.apply(reply, now: now())
    guard save(session) else {
      return String(localized: "The sign-in couldn't be stored: the system's secure storage refused it.", bundle: .module, comment: "Error signing in with ChatGPT: the Keychain refused to store it.")
    }
    generation += 1
    endedReason = nil
    self.session = session
    return nil
  }

  private func finish(_ pending: Pending, error: String?) {
    guard self.pending === pending else { return }
    self.pending = nil
    isSigningIn = false
    if error != nil, !pending.savedClientID.isEmpty, pending.port != 0, !pending.answered {
      // ChatGPT never came back. Its page may have refused the saved
      // registration (deleted in ChatGPT's settings, or another account's),
      // which it says there and not to Compass: register anew next time.
      forgetRegistration(pending.savedClientID)
    }
    pending.timeout?.cancel()
    pending.server?.stop()
    pending.done?.resume(returning: error)
    pending.done = nil
  }

  // MARK: The tokens

  private func save(_ session: ChatGPTOAuth.Session) -> Bool {
    guard let data = try? JSONEncoder().encode(session) else { return false }
    return store.write(data, Self.sessionKey)
  }

  private func clear() {
    generation += 1
    session = nil
    _ = store.write(nil, Self.sessionKey)
  }

  static var signInMessage: String {
    String(localized: "Sign in with ChatGPT in Compass's AI settings.", bundle: .module, comment: "Error in the chat when using a ChatGPT plan without being signed in.")
  }

  /// A token good for a request, refreshed if it's close to expiring; or why
  /// there's none.
  public func accessToken() async -> Result<String, ChatGPTError> {
    if let refreshing { return await refreshing.value }
    guard let session else { return .failure(ChatGPTError(endedReason ?? Self.signInMessage)) }
    if session.isFresh(now()) { return .success(session.accessToken) }
    // Not canceled with the request that asked: the refresh token is spent
    // once it's sent, and the new one must be kept.
    let task = Task { await refresh(session) }
    refreshing = task
    let result = await task.value
    return result
  }

  private func refresh(_ old: ChatGPTOAuth.Session) async -> Result<String, ChatGPTError> {
    defer { refreshing = nil }
    let started = generation
    let (body, status) = await post(
      server.token, ChatGPTOAuth.refreshBody(clientID: old.clientID, refreshToken: old.refreshToken))
    guard started == generation else {
      // Signed out, or in again, meanwhile: theirs stands.
      return session.map { .success($0.accessToken) } ?? .failure(ChatGPTError(Self.signInMessage))
    }
    switch ChatGPTOAuth.parseTokenReply(status: status, body: body) {
    case .success(let reply):
      var session = old
      session.apply(reply, now: now())
      self.session = session
      _ = save(session)
      return .success(session.accessToken)
    case .failure(let error):
      // A network or server failure keeps the tokens for the next try.
      guard error.needsSignIn else { return .failure(ChatGPTError(error.message)) }
      // Over: the registration stays for signing in again, unless it's what
      // ChatGPT no longer knows.
      if error.code == "invalid_client" { forgetRegistration(old.clientID) }
      clear()
      let ended = String(localized: "Your ChatGPT sign-in has ended. Sign in again in Compass's AI settings.", bundle: .module, comment: "Error in the chat: the ChatGPT sign-in expired or was revoked.")
      endedReason = ended
      return .failure(ChatGPTError(ended))
    }
  }

  // MARK: Signing out

  /// Forgets the tokens at once, then has ChatGPT revoke them: whether it
  /// confirmed.
  public func signOut() async -> Bool {
    cancelSignIn()
    endedReason = nil
    guard let old = session else { return true }
    clear()
    guard let (discovery, status) = try? await transport(URLRequest(url: server.discovery)), status == 200,
      let endpoint = ChatGPTOAuth.revocationEndpoint(discovery, server: server.discovery)
    else { return false }
    // An empty 200, also for a token already invalid.
    return await post(endpoint, ChatGPTOAuth.revokeBody(clientID: old.clientID, refreshToken: old.refreshToken)).1 == 200
  }

  /// The reply and its status; 0 if the server couldn't be reached.
  private func post(_ url: URL, _ body: String) async -> (Data, Int) {
    var request = URLRequest(url: url)
    request.httpMethod = "POST"
    request.httpBody = Data(body.utf8)
    request.timeoutInterval = 30
    request.setValue("application/x-www-form-urlencoded", forHTTPHeaderField: "content-type")
    request.setValue("application/json", forHTTPHeaderField: "accept")
    return (try? await transport(request)) ?? (Data(), 0)
  }
}
