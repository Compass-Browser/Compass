// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import Foundation
import Testing

@testable import CompassClaude

/// Sign in with ChatGPT (the desktop's ChatGPTOAuthTest and
/// ChatGPTAccountBrowserTest): the redirect is a real request to the
/// loopback port, the token server a fake.
@MainActor
@Suite(.serialized)
struct ChatGPTTests {
  private final class Secrets {
    var values: [String: Data] = [:]
    var refuses = false
    subscript(key: String) -> String? { values[key].map { String(decoding: $0, as: UTF8.self) } }
    var store: ChatGPTAccount.Store {
      .init(
        read: { self.values[$0] },
        write: { data, key in
          if self.refuses, data != nil { return false }
          self.values[key] = data
          return true
        })
    }
  }

  /// OpenAI's token endpoint and discovery document.
  private actor Server {
    var forms: [[String: String]] = []
    var replies: [(JSONValue, Int)] = []
    var delay: Duration = .zero
    func reply(_ json: JSONValue, _ status: Int = 200) { replies.append((json, status)) }
    /// One not taken by a refused sign-in goes.
    func clear() { replies = [] }
    func slowDown(_ delay: Duration) { self.delay = delay }
    func handle(_ request: URLRequest) async throws -> (Data, Int) {
      if request.url?.lastPathComponent == "openid-configuration" {
        return (JSONValue.object(["revocation_endpoint": "https://auth.openai.com/oauth/revoke"]).encoded(), 200)
      }
      let query = URLComponents(string: "?" + String(decoding: request.httpBody ?? Data(), as: UTF8.self))
      forms.append(Dictionary((query?.queryItems ?? []).map { ($0.name, $0.value ?? "") }, uniquingKeysWith: { $1 }))
      try? await Task.sleep(for: delay)
      if request.url?.lastPathComponent == "revoke" { return (Data(), 200) }
      if replies.isEmpty { throw URLError(.notConnectedToInternet) }
      let (json, status) = replies.removeFirst()
      return (json.encoded(), status)
    }
  }

  private let secrets = Secrets()
  private let server = Server()

  private func account() -> ChatGPTAccount {
    let account = ChatGPTAccount(store: secrets.store, transport: { [server] in try await server.handle($0) })
    account.preferredPort = 0
    return account
  }

  private static func idToken(client: String, nonce: String, issuer: String = ChatGPTOAuth.issuer, expiry: Double = 4e9) -> String {
    let claims: JSONValue = [
      "iss": .string(issuer), "aud": [.string(client)], "nonce": .string(nonce), "exp": .number(expiry), "sub": "user-1",
      "email": "ada@example.com",
    ]
    let payload = claims.encoded().base64EncodedString().replacingOccurrences(of: "=", with: "")
      .replacingOccurrences(of: "+", with: "-").replacingOccurrences(of: "/", with: "_")
    return "e30.\(payload).sig"
  }

  private static func tokens(_ n: Int, client: String = "oaiapp_1", nonce: String = "", scope: String = ChatGPTOAuth.scopes) -> JSONValue {
    [
      "access_token": .string("access-\(n)"), "refresh_token": .string("refresh-\(n)"), "expires_in": 3600,
      "id_token": .string(idToken(client: client, nonce: nonce)), "scope": .string(scope),
    ]
  }

  private static func query(_ url: URL) -> [String: String] {
    Dictionary(
      (URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems ?? []).map { ($0.name, $0.value ?? "") },
      uniquingKeysWith: { $1 })
  }

  /// Signs in; the page answers with `answer`'s query, and what the
  /// redirect showed comes back too.
  private func signIn(
    _ account: ChatGPTAccount, scope: String = ChatGPTOAuth.scopes, client: String = "oaiapp_1",
    answer: @escaping ([String: String]) -> String = { "code=c%2B1&client_id=oaiapp_1&state=\($0["state"]!)" }
  ) async -> (error: String?, sent: [String: String], page: String) {
    var sent: [String: String] = [:]
    var browser: Task<String, Never>?
    let error = await account.signIn { url in
      sent = Self.query(url)
      let request = sent
      browser = Task {
        await server.clear()
        await server.reply(Self.tokens(1, client: client, nonce: request["nonce"]!, scope: scope))
        let back = URL(string: request["redirect_uri"]! + "?" + answer(request))!
        return (try? await URLSession.shared.data(from: back)).map { String(decoding: $0.0, as: UTF8.self) } ?? ""
      }
    }
    return (error, sent, await browser?.value ?? "")
  }

  @Test func signsInTheFirstTime() async throws {
    let account = account()
    #expect(!account.isSignedIn)
    let (error, sent, page) = await signIn(account)
    #expect(error == nil)
    #expect(page.contains("You're signed in"))
    #expect(sent["client_id"] == "dynamic_agent_client")
    #expect(sent["agent_name_hint"] == "Compass")
    #expect(sent["scope"] == "openid profile email offline_access resource.invoke chatgpt.tokens.use.direct")
    #expect(sent["resource"] == "https://api.openai.com/v1")
    #expect(sent["code_challenge_method"] == "S256")
    #expect(sent["ext_agent_host_id"]?.hasPrefix("urn:uuid:") == true)
    #expect(sent["redirect_uri"]?.wholeMatch(of: /http:\/\/127\.0\.0\.1:\d+\/auth\/callback/) != nil)
    let form = try #require(await server.forms.first)
    #expect(form["grant_type"] == "authorization_code")
    #expect(form["client_id"] == "oaiapp_1")
    #expect(form["code"] == "c+1")
    #expect(form["redirect_uri"] == sent["redirect_uri"])
    #expect(ChatGPTOAuth.codeChallenge(form["code_verifier"] ?? "") == sent["code_challenge"])

    #expect(account.isSignedIn && !account.isSigningIn)
    #expect(account.email == "ada@example.com")
    #expect(await account.accessToken() == .success("access-1"))
    // The next run is still signed in, and signs in again as the same client.
    let next = self.account()
    #expect(next.isSignedIn && next.email == "ada@example.com")
    let again = await signIn(next).sent
    #expect(again["client_id"] == "oaiapp_1")
    #expect(again["agent_name_hint"] == nil)
    #expect(again["login_hint"] == "ada@example.com")
    #expect(again["ext_agent_host_id"] == sent["ext_agent_host_id"])
  }

  @Test func refusals() async {
    let account = account()
    #expect(
      await signIn(account) { "error=access_denied&state=\($0["state"]!)" }.error == "You didn't allow Compass to use ChatGPT.")
    #expect(await signIn(account) { "client_id=oaiapp_1&state=\($0["state"]!)" }.error?.contains("no sign-in code") == true)
    // The registration's client is kept even so; without the plan's scope
    // the sign-in is no use.
    #expect(await signIn(account, scope: "openid").error?.contains("didn't let Compass use your plan") == true)
    #expect(secrets[ChatGPTAccount.clientKey] == "oaiapp_1")
    // Another client than Compass's: registered anew next time.
    #expect(
      await signIn(account) { "code=c&client_id=oaiapp_2&state=\($0["state"]!)" }.error?.contains("another registration") == true)
    #expect(secrets[ChatGPTAccount.clientKey] == nil)
    // An ID token for someone else's sign-in.
    #expect(await signIn(account, client: "oaiapp_9").error?.contains("wasn't for this sign-in") == true)
    secrets.refuses = true
    #expect(await signIn(account).error?.contains("couldn't be stored") == true)
    #expect(!account.isSignedIn)
  }

  @Test func aStrangersRedirectIsIgnored() async throws {
    let account = account()
    var pages: [String] = []
    let error = await account.signIn { url in
      let back = Self.query(url)["redirect_uri"]!
      Task {
        let data = try? await URLSession.shared.data(from: URL(string: back + "?code=evil&state=wrong")!).0
        pages.append(String(decoding: data ?? Data(), as: UTF8.self))
        let other = try? await URLSession.shared.data(from: URL(string: back.replacingOccurrences(of: "/auth/callback", with: "/favicon.ico"))!).1
        pages.append("\((other as? HTTPURLResponse)?.statusCode ?? 0)")
        account.cancelSignIn()
      }
    }
    #expect(error == "")
    #expect(pages.first?.contains("isn't from Compass's current sign-in") == true)
    #expect(pages.last == "404")
    #expect(await server.forms.isEmpty)
  }

  /// ChatGPT's page refuses a client it no longer knows without coming
  /// back: the next sign-in registers anew.
  @Test func unansweredRegistersAnew() async {
    let account = account()
    _ = await signIn(account)
    #expect(await account.signIn { _ in account.cancelSignIn() } == "")
    #expect(secrets[ChatGPTAccount.clientKey] == nil)
    #expect(await signIn(account).sent["client_id"] == "dynamic_agent_client")
    // Timed out.
    account.signInTimeout = .milliseconds(20)
    #expect(await account.signIn { _ in } == "The sign-in timed out. Try again.")
    #expect(account.isSignedIn)
  }

  @Test func signingInAgainStartsOver() async {
    let account = account()
    var second: Task<String?, Never>?
    let first = await account.signIn { _ in second = Task { await signIn(account).error } }
    #expect(first == "")
    #expect(await second?.value == nil)
    #expect(account.isSignedIn)
  }

  /// The listener opens again on the same port (the system closes it when
  /// the app is suspended).
  @Test func resumes() async {
    let account = account()
    let error = await account.signIn { url in
      let request = Self.query(url)
      Task {
        await account.resumeSignIn()
        await server.reply(Self.tokens(1, nonce: request["nonce"]!))
        _ = try? await URLSession.shared.data(
          from: URL(string: request["redirect_uri"]! + "?code=c&client_id=oaiapp_1&state=\(request["state"]!)")!)
      }
    }
    #expect(error == nil && account.isSignedIn)
  }

  @Test func refreshes() async {
    let account = account()
    _ = await signIn(account)
    account.now = { Date().addingTimeInterval(3590) }
    // The network is down: the tokens stay.
    #expect(await account.accessToken() == .failure(ChatGPTError("Couldn't reach ChatGPT. Check the connection.")))
    #expect(account.isSignedIn)
    // One refresh for every request waiting; the refresh token rotates.
    await server.reply(Self.tokens(2))
    await server.slowDown(.milliseconds(50))
    async let one = account.accessToken()
    async let two = account.accessToken()
    #expect(await [one, two] == [.success("access-2"), .success("access-2")])
    #expect(await server.forms.count == 3)
    #expect(await server.forms.last?["refresh_token"] == "refresh-1")
    #expect(self.account().isSignedIn)
    account.now = { Date().addingTimeInterval(9000) }
    await server.reply(["error": "invalid_grant"], 400)
    #expect(await account.accessToken() == .failure(ChatGPTError("Your ChatGPT sign-in has ended. Sign in again in Compass's AI settings.")))
    #expect(await server.forms.last?["refresh_token"] == "refresh-2")
    #expect(!account.isSignedIn && account.endedReason != nil)
    #expect(secrets[ChatGPTAccount.sessionKey] == nil)
    #expect(secrets[ChatGPTAccount.clientKey] == "oaiapp_1")
  }

  @Test func signsOut() async {
    let account = account()
    _ = await signIn(account)
    account.now = { Date().addingTimeInterval(3590) }
    await server.reply(Self.tokens(2))
    await server.slowDown(.milliseconds(80))
    // A refresh under way doesn't bring the sign-in back.
    async let token = account.accessToken()
    try? await Task.sleep(for: .milliseconds(20))
    #expect(await account.signOut())
    #expect(await token == .failure(ChatGPTError(ChatGPTAccount.signInMessage)))
    #expect(!account.isSignedIn)
    #expect(secrets[ChatGPTAccount.sessionKey] == nil)
    #expect(await server.forms.last?["token"] == "refresh-1")
  }

  @Test func readsReplies() {
    let now = Date(timeIntervalSince1970: 1_000_000)
    func check(_ token: String) -> Bool {
      if case .success = ChatGPTOAuth.checkIDToken(token, clientID: "c", nonce: "n", now: now) { true } else { false }
    }
    #expect(check(Self.idToken(client: "c", nonce: "n", expiry: 999_980)))
    #expect(!check(Self.idToken(client: "c", nonce: "n", expiry: 999_960)))
    #expect(!check(Self.idToken(client: "c", nonce: "n", issuer: "https://evil.example")))
    #expect(!check(Self.idToken(client: "d", nonce: "n")))
    #expect(!check("nope"))
    let discovery = Data(#"{"revocation_endpoint": "https://evil.example/revoke"}"#.utf8)
    #expect(ChatGPTOAuth.revocationEndpoint(discovery, server: ChatGPTOAuth.Server.openAI.discovery) == nil)
  }

  // MARK: The plan's requests

  @Test func planRequests() throws {
    let body: JSONValue = [
      "model": "gpt-6.1-terra", "thinking": ["type": "adaptive"], "max_tokens": 64000,
      "tools": [["name": "read_page", "description": "Reads.", "input_schema": ["type": "object"]]],
      "messages": [
        ["role": "user", "content": "Hi"],
        ["role": "assistant", "content": [["type": "tool_use", "id": "t1", "name": "read_page", "input": [:]]]],
        ["role": "user", "content": [["type": "tool_result", "tool_use_id": "t1", "content": "Text"]]],
      ],
    ]
    let key = OpenAIEdge.request(from: body, provider: .openAI)
    let plan = OpenAIEdge.request(from: body, provider: .openAI, chatgpt: true)
    #expect(key["stream"] == nil && plan["stream"] == true && plan["store"] == false)
    #expect(plan["max_output_tokens"] == nil)
    let group = try #require(plan["tools"]?.array?.first)
    #expect(plan["tools"]?.array?.count == 1)
    #expect(group["type"] == "namespace" && group["name"] == "compass")
    #expect(group["tools"] == key["tools"])
    #expect(plan["input"]?.array?[1]["namespace"] == "compass")
    #expect(key["input"]?.array?[1]["namespace"] == nil)
  }

  @Test func planErrorsAndModels() {
    let limit = Data(#"{"error": {"code": "subscription_sharing_usage_limit_exceeded", "message": "no"}}"#.utf8)
    #expect(ClaudeEndpoint.describeError(status: 429, body: limit, provider: .openAI).contains("chatgpt.com/settings/usage"))
    var stream = OpenAIEdge.Stream(provider: .openAI)
    _ = stream.feed(#"{"type": "response.failed", "response": {"error": {"code": "subscription_sharing_user_not_eligible", "message": "no"}}}"#)
    #expect(stream.error?.contains("can't be used in other apps") == true)
    let models = Data(
      #"{"models": [{"slug": "b", "display_name": "B", "visibility": "list"}, {"slug": "h", "visibility": "hide"}, {"slug": "a"}]}"#.utf8)
    #expect(
      ClaudeEndpoint.parseModels(models, provider: .openAI)
        == [ClaudeModel(id: "b", displayName: "B"), ClaudeModel(id: "a", displayName: "a")])
  }

  /// The sidebar's small requests: a fresh token, and a streamed reply.
  @Test func smallRequests() async throws {
    final class Sent: @unchecked Sendable { var request: URLRequest? }
    let sent = Sent()
    let quick = ClaudeQuick(
      endpoint: { .chatGPT { .success("plan-token") } }, isOn: { _ in true },
      transport: { request in
        sent.request = request
        let stream = #"""
          event: response.output_text.delta
          data: {"type": "response.output_text.delta", "output_index": 0, "delta": "{\"name\": "}

          event: response.output_text.delta
          data: {"type": "response.output_text.delta", "output_index": 0, "delta": "\"Rust\"}"}

          event: response.completed
          data: {"type": "response.completed", "response": {"output": []}}
          """#
        return (Data(stream.utf8), 200)
      })
    let result = await quick.ask(.init(feature: ClaudeQuick.nameLinkFoldersKey, system: "Name it.", user: "- A"))
    #expect(result == .success(["name": "Rust"]))
    #expect(sent.request?.url?.absoluteString == "https://api.openai.com/v1/responses")
    #expect(sent.request?.value(forHTTPHeaderField: "Authorization") == "Bearer plan-token")
    #expect(sent.request?.httpBody.flatMap(JSONValue.parse)?["stream"] == true)
    // Signed out meanwhile: nothing is sent.
    sent.request = nil
    let out = ClaudeQuick(
      endpoint: { .chatGPT { .failure(ChatGPTError("Ended")) } }, isOn: { _ in true },
      transport: { request in
        sent.request = request
        return (Data(), 200)
      })
    #expect(await out.ask(.init(feature: ClaudeQuick.nameLinkFoldersKey, system: "Name it.", user: "- A")) == .failure(.failed))
    #expect(sent.request == nil)
  }
}
