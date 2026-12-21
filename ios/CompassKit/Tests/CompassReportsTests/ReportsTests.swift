// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CryptoKit
import Foundation
import Testing

@testable import CompassReports

private func freshDefaults() -> UserDefaults {
  UserDefaults(suiteName: "CompassReportsTests-\(UUID().uuidString)")!
}

private let client = ReportClient(os: "18", version: "0.3.0", channel: .beta, language: "it")

private func day(_ string: String) -> Date {
  ISO8601DateFormatter().date(from: string)!
}

struct SchemaTests {
  let schema: ReportsSchema

  init() throws { schema = try ReportsSchema() }

  @Test func everyPingFieldIsAllowed() {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    for counter in Analytics.Counter.allCases { analytics.count(counter) }
    for use in Analytics.Use.allCases { analytics.count(use) }
    analytics.countSettingsOpen()
    for pane in SettingsPane.allCases {
      analytics.countSettingsPane(pane)
      analytics.countSettingsChange(pane)
    }
    let ping = analytics.ping(
      client: client,
      states: .init(
        spaces: 3, profiles: 2, boosts: 1, syncEnabled: true, adblockEnabled: true, defaultBrowser: false,
        more: allStates))
    // Every field iOS sends is set, so each is checked.
    let json = Reports.encode(ping)
    let object = try! JSONSerialization.jsonObject(with: json) as! [String: Any]
    #expect((object["features"] as! [String: Any]).count == 12)
    #expect((object["uses"] as! [String: Any]).count == Analytics.Use.allCases.count)
    #expect((object["states"] as! [String: Any]).count == 6)
    let settings = object["settings"] as! [String: Any]
    #expect(settings["opens"] as? Int == 1)
    #expect((settings["panes"] as! [String: Int]).count == 10)
    #expect((settings["changes"] as! [String: Int]).count == 10)
    #expect(schema.errors(json, as: "ping") == [])
  }

  private var allStates: Ping.States {
    var states = Ping.States()
    states.aiProvider = "openai"
    states.aiMemory = true
    states.theme = "dark"
    states.autoArchiveHours = 12
    states.linkRoutingRules = 2
    states.liveFolders = 1
    return states
  }

  /// The pane ids are the schema's, both for panes and changes.
  @Test func settingsPanesAreTheSchemas() {
    let ping = schema.branch("ping")["properties"] as! [String: Any]
    let settings = (ping["settings"] as! [String: Any])["properties"] as! [String: Any]
    for group in ["panes", "changes"] {
      let panes = (settings[group] as! [String: Any])["properties"] as! [String: Any]
      #expect(Set(panes.keys) == Set(SettingsPane.allCases.map(\.rawValue)))
    }
  }

  /// Nothing counted and no states: no uses, states or settings, not even
  /// empty ones.
  @Test func emptyGroupsAreLeftOut() {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    let ping = analytics.ping(client: client, states: .init(spaces: 1))
    #expect(ping.uses == nil && ping.states == nil && ping.settings == nil)
    let object = try! JSONSerialization.jsonObject(with: Reports.encode(ping)) as! [String: Any]
    #expect(object["uses"] == nil && object["states"] == nil && object["settings"] == nil)
    // One of each: only that one in its group.
    analytics.count(.findOpens)
    analytics.countSettingsChange(.ai)
    var more = Ping.States()
    more.aiMemory = false
    let one = analytics.ping(client: client, states: .init(more: more))
    let json = Reports.encode(one)
    let oneObject = try! JSONSerialization.jsonObject(with: json) as! [String: Any]
    #expect(oneObject["uses"] as? [String: Int] == ["find_opens": 1])
    #expect(oneObject["states"] as? [String: Bool] == ["ai_memory": false])
    #expect(oneObject["settings"] as? [String: [String: Int]] == ["changes": ["ai": 1]])
    #expect(schema.errors(json, as: "ping") == [])
  }

  /// Values the schema doesn't list are left out; counts stay in range.
  @Test func statesOutsideTheSchemaAreLeftOut() {
    var more = Ping.States()
    more.aiProvider = "mistral"
    more.theme = "sepia"
    more.autoArchiveHours = -3
    more.liveFolders = 1_000_000
    let ping = Analytics(defaults: freshDefaults()).ping(client: client, states: .init(more: more))
    #expect(ping.states?.aiProvider == nil)
    #expect(ping.states?.theme == nil)
    #expect(ping.states?.autoArchiveHours == 0)
    #expect(ping.states?.liveFolders == Analytics.maxCount)
    #expect(schema.errors(Reports.encode(ping), as: "ping") == [])
  }

  @Test func aPingWithoutStatesIsAllowed() {
    let ping = Analytics(defaults: freshDefaults()).ping(client: client, states: .init())
    #expect(schema.errors(Reports.encode(ping), as: "ping") == [])
  }

  @Test func countsStayInRange() {
    let ping = Analytics(defaults: freshDefaults()).ping(client: client, states: .init(spaces: 1_000_000, boosts: -1))
    #expect(ping.features.spaces == Analytics.maxCount)
    #expect(ping.features.boosts == 0)
    #expect(schema.errors(Reports.encode(ping), as: "ping") == [])
  }

  @Test func feedbackIsAllowed() {
    let system = SystemInfo.current()
    let full = FeedbackReport(kind: .bug, text: " It crashed \n", contact: "me@example.com", client: client, system: system)
    #expect(full.text == "It crashed")
    #expect(schema.errors(Reports.encode(full), as: "feedback") == [])
    let bare = FeedbackReport(kind: .idea, text: String(repeating: "a", count: 6000), contact: "  ", client: client, system: nil)
    #expect(bare.contact == nil)
    #expect(bare.text.count == FeedbackReport.maxText)
    #expect(schema.errors(Reports.encode(bare), as: "feedback") == [])
    #expect(!FeedbackReport(kind: .bug, text: "  ", contact: nil, client: client, system: nil).isValid)
  }

  @Test func crashIsAllowed() {
    #expect(schema.errors(Reports.encode(CrashReport(note: "Watching a video", client: client)), as: "crash") == [])
    let bare = CrashReport(note: "  ", client: client)
    #expect(bare.note == nil)
    #expect(schema.errors(Reports.encode(bare), as: "crash") == [])
  }

  /// The checker itself: a field the schema doesn't list is refused.
  @Test func unknownFieldsAreRefused() {
    var object = try! JSONSerialization.jsonObject(with: Reports.encode(CrashReport(note: nil, client: client))) as! [String: Any]
    object["device_id"] = "abc"
    let json = try! JSONSerialization.data(withJSONObject: object)
    #expect(schema.errors(json, as: "crash") == ["$: device_id not allowed"])
  }

  @Test func theClientIsThisApp() {
    let current = ReportClient.current(channel: .dev)
    #expect(current.platform == "ios")
    #expect(schema.errors(Reports.encode(CrashReport(note: nil, client: current)), as: "crash") == [])
    #expect(ReportClient.language("it-IT") == "it")
    #expect(ReportClient.language("pt_BR") == "pt")
    #expect(ReportClient.language("zh-Hans") == "zh")
    #expect(ReportClient.language("Base") == "en")
    #expect(ReportClient.version(marketing: "0.3.0") == "0.3.0")
    #expect(ReportClient.version(marketing: "1") == "0.0")
    #expect(ReportClient.version(marketing: "0.3.0-beta") == "0.0")
    // An archive's build number wins; a development build's "1" doesn't.
    #expect(ReportClient.version(build: "20261128.2009", marketing: "0.3.0") == "20261128.2009")
    #expect(ReportClient.version(build: "1", marketing: "0.3.0") == "0.3.0")
  }
}

struct AnalyticsTests {
  @Test func offByDefaultAndOffSendsNothing() async {
    let analytics = Analytics(defaults: freshDefaults())
    #expect(!analytics.isEnabled)
    #expect(!analytics.wasAsked)
    analytics.count(.peekOpens)
    #expect(analytics.value(.peekOpens) == 0)
    #expect(!analytics.isDue(now: day("2026-12-20T10:00:00Z")))
    var calls = 0
    let sent = await analytics.sendIfDue(now: day("2026-12-20T10:00:00Z"), client: client, states: .init()) { _ in
      calls += 1
      return true
    }
    #expect(!sent)
    #expect(calls == 0)
  }

  @Test func oncePerUTCDay() async {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    var bodies: [Data] = []
    let send: (Data) async -> Bool = { body in
      bodies.append(body)
      return true
    }
    #expect(await analytics.sendIfDue(now: day("2026-12-20T00:30:00Z"), client: client, states: .init(), send: send))
    // Later the same UTC day: nothing.
    #expect(!(await analytics.sendIfDue(now: day("2026-12-20T23:59:00Z"), client: client, states: .init(), send: send)))
    #expect(!analytics.isDue(now: day("2026-12-20T23:59:00Z")))
    // The next UTC day, even an hour later.
    #expect(analytics.isDue(now: day("2026-12-21T00:00:01Z")))
    #expect(await analytics.sendIfDue(now: day("2026-12-21T00:00:01Z"), client: client, states: .init(), send: send))
    #expect(bodies.count == 2)
  }

  @Test func countsStartOverAfterEachAttempt() async {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    analytics.count(.peekOpens)
    analytics.count(.peekOpens)
    analytics.count(.crashes)
    var sent: Ping?
    // The server refuses it: the day is over all the same, and the counts
    // start over.
    let ok = await analytics.sendIfDue(now: day("2026-12-20T10:00:00Z"), client: client, states: .init(spaces: 2)) { body in
      sent = try? JSONDecoder().decode(Ping.self, from: body)
      return false
    }
    #expect(!ok)
    #expect(sent?.features.peekOpens == 2)
    #expect(sent?.crashes == 1)
    #expect(sent?.features.spaces == 2)
    #expect(analytics.value(.peekOpens) == 0)
    #expect(analytics.value(.crashes) == 0)
    #expect(!analytics.isDue(now: day("2026-12-20T18:00:00Z")))
    // Not taken: not kept as the last one sent.
    #expect(analytics.lastPing == nil)
  }

  @Test func theLastPingSentIsKept() async {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    var body = Data()
    await analytics.sendIfDue(now: day("2026-12-20T10:00:00Z"), client: client, states: .init()) {
      body = $0
      return true
    }
    #expect(analytics.lastPing == String(decoding: body, as: UTF8.self))
  }

  @Test func turningItOffClearsTheCounts() {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    analytics.count(.translations)
    analytics.count(.commandBarOpens)
    #expect(analytics.value(.translations) == 1)
    analytics.count(.aiMessages)
    analytics.countSettingsOpen()
    analytics.countSettingsPane(.privacy)
    analytics.countSettingsChange(.privacy)
    #expect(analytics.value(.aiMessages) == 1)
    #expect(analytics.settingsChangeValue(.privacy) == 1)
    analytics.isEnabled = false
    #expect(Analytics.Counter.allCases.allSatisfy { analytics.value($0) == 0 })
    #expect(Analytics.Use.allCases.allSatisfy { analytics.value($0) == 0 })
    #expect(analytics.settingsOpens == 0)
    #expect(SettingsPane.allCases.allSatisfy { analytics.settingsPaneValue($0) == 0 && analytics.settingsChangeValue($0) == 0 })
    analytics.isEnabled = true
    #expect(analytics.value(.translations) == 0)
  }

  @Test func offCountsNoUsesOrSettings() {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.count(.readerOpens)
    analytics.countSettingsOpen()
    analytics.countSettingsPane(.ai)
    analytics.countSettingsChange(.ai)
    #expect(analytics.value(.readerOpens) == 0)
    #expect(analytics.settingsOpens == 0)
    #expect(analytics.settingsPaneValue(.ai) == 0)
    #expect(analytics.settingsChangeValue(.ai) == 0)
  }

  @Test func usesAndSettingsStartOverAfterEachAttempt() async {
    let analytics = Analytics(defaults: freshDefaults())
    analytics.isEnabled = true
    analytics.count(.tidyTodayRuns)
    analytics.count(.tidyTodayRuns)
    analytics.countSettingsOpen()
    analytics.countSettingsPane(.passwords)
    var sent: Ping?
    await analytics.sendIfDue(now: day("2026-12-20T10:00:00Z"), client: client, states: .init()) { body in
      sent = try? JSONDecoder().decode(Ping.self, from: body)
      return true
    }
    #expect(sent?.uses?.tidyTodayRuns == 2)
    #expect(sent?.settings == Ping.Settings(opens: 1, panes: ["passwords": 1]))
    #expect(analytics.value(.tidyTodayRuns) == 0)
    #expect(analytics.settingsOpens == 0)
    #expect(analytics.settingsPaneValue(.passwords) == 0)
  }

  @Test func utcDays() {
    #expect(Analytics.utcDay(day("2026-12-20T23:59:59Z")) == "2026-12-20")
    #expect(Analytics.utcDay(day("2026-12-21T00:00:00Z")) == "2026-12-21")
    // Late evening in New York is the next UTC day.
    #expect(Analytics.utcDay(day("2026-12-20T21:00:00-05:00")) == "2026-12-21")
  }
}

struct AnalyticsAskTests {
  @Test func existingUsersAreAskedOnce() {
    // An existing user on a launch without What's new: asked.
    #expect(AnalyticsAsk.decide(asked: false, onboardingShows: false, updatedThisLaunch: false, deferredVersion: nil, running: "20261220.1200") == .ask)
    // Answered or dismissed already: never again.
    #expect(AnalyticsAsk.decide(asked: true, onboardingShows: false, updatedThisLaunch: false, deferredVersion: nil, running: "20261220.1200") == .no)
    // A fresh install: the onboarding has the step.
    #expect(AnalyticsAsk.decide(asked: false, onboardingShows: true, updatedThisLaunch: false, deferredVersion: nil, running: "20261220.1200") == .no)
  }

  @Test func notWithWhatsNew() {
    // The update's first launch shows What's new: later.
    #expect(AnalyticsAsk.decide(asked: false, onboardingShows: false, updatedThisLaunch: true, deferredVersion: nil, running: "20261220.1200") == .later)
    // The next launch of that version asks, even with the What's new card
    // still there.
    #expect(AnalyticsAsk.decide(asked: false, onboardingShows: false, updatedThisLaunch: true, deferredVersion: "20261220.1200", running: "20261220.1200") == .ask)
    // Another update before it was asked: later again.
    #expect(AnalyticsAsk.decide(asked: false, onboardingShows: false, updatedThisLaunch: true, deferredVersion: "20261220.1200", running: "20261222.0900") == .later)
    // A development build has no What's new.
    #expect(AnalyticsAsk.decide(asked: false, onboardingShows: false, updatedThisLaunch: false, deferredVersion: nil, running: nil) == .ask)
  }
}

struct ProofOfWorkTests {
  @Test func findsTheSmallestNonce() async {
    let challenge = "c2f1a0b9"
    let nonce = try! #require(await ProofOfWork.solve(challenge: challenge, bits: 12))
    #expect(ProofOfWork.verify(challenge: challenge, bits: 12, nonce: nonce))
    for smaller in 0..<nonce { #expect(!ProofOfWork.verify(challenge: challenge, bits: 12, nonce: smaller)) }
    // The input is "<challenge>:<decimal nonce>" in UTF-8.
    let digest = SHA256.hash(data: Data("\(challenge):\(nonce)".utf8))
    #expect(ProofOfWork.leadingZeroBits(digest) >= 12)
  }

  @Test func zeroBitsIsNonceZero() {
    #expect(ProofOfWork.search(challenge: "x", bits: 0) == 0)
  }

  @Test func refusesImpossibleWork() {
    #expect(ProofOfWork.search(challenge: "x", bits: 33) == nil)
    #expect(ProofOfWork.search(challenge: "x", bits: -1) == nil)
  }

  @Test func countsLeadingZeroBits() {
    #expect(ProofOfWork.leadingZeroBits([0x00, 0x00, 0x80]) == 16)
    #expect(ProofOfWork.leadingZeroBits([0x00, 0x0F]) == 12)
    #expect(ProofOfWork.leadingZeroBits([0xFF]) == 0)
    #expect(ProofOfWork.leadingZeroBits([0x00, 0x00]) == 16)
  }
}

struct MultipartTests {
  @Test func bodyShape() {
    let multipart = Multipart(
      parts: [
        .init(name: "report", contentType: "application/json", data: Data("{\"a\":1}".utf8)),
        .init(name: "screenshot", filename: "screenshot.jpg", contentType: "image/jpeg", data: Data([0xFF, 0xD8])),
      ], boundary: "B0UND")
    #expect(multipart.contentType == "multipart/form-data; boundary=B0UND")
    var expected = Data(
      "--B0UND\r\nContent-Disposition: form-data; name=\"report\"\r\nContent-Type: application/json\r\n\r\n{\"a\":1}\r\n".utf8)
    expected.append(
      Data(
        "--B0UND\r\nContent-Disposition: form-data; name=\"screenshot\"; filename=\"screenshot.jpg\"\r\nContent-Type: image/jpeg\r\n\r\n"
          .utf8))
    expected.append(Data([0xFF, 0xD8]))
    expected.append(Data("\r\n--B0UND--\r\n".utf8))
    #expect(multipart.body == expected)
  }

  @Test func boundariesDiffer() {
    #expect(Multipart(parts: []).boundary != Multipart(parts: []).boundary)
  }
}

struct CrashStoreTests {
  private func store() -> CrashStore {
    CrashStore(directory: FileManager.default.temporaryDirectory.appendingPathComponent("CrashStoreTests-\(UUID().uuidString)"))
  }

  @Test func keepsAFewNewestUntilAnswered() {
    let crashes = store()
    for i in 0..<5 { #expect(crashes.add(Data("{\"n\":\(i)}".utf8), received: Date(timeIntervalSince1970: 1_800_000_000 + Double(i)))) }
    let pending = crashes.pending
    #expect(pending.count == CrashStore.maxPending)
    #expect(pending.map { String(decoding: $0.dump, as: UTF8.self) } == ["{\"n\":2}", "{\"n\":3}", "{\"n\":4}"])
    crashes.remove(pending[0].id)
    #expect(crashes.pending.count == 2)
  }

  @Test func refusesWhatTheServerWouldRefuse() {
    let crashes = store()
    #expect(!crashes.add(Data(count: ReportsServer.maxDump + 1)))
    #expect(!crashes.add(Data()))
    #expect(crashes.pending.isEmpty)
  }
}

/// The server's side of feedback, played by a URLProtocol: a challenge,
/// then the report with the solved nonce.
@Suite(.serialized)
struct ServerTests {
  @Test func feedbackSolvesTheChallenge() async throws {
    let config = URLSessionConfiguration.ephemeral
    config.protocolClasses = [StubServer.self]
    let server = ReportsServer(baseURL: URL(string: "https://reports.test")!, session: URLSession(configuration: config))
    StubServer.reset()
    let report = Reports.encode(FeedbackReport(kind: .idea, text: "More colors", contact: nil, client: client, system: nil))
    try await server.sendFeedback(report, screenshot: (Data([1, 2, 3]), "image/png"))
    let requests = StubServer.requests
    #expect(requests.map { "\($0.httpMethod ?? "") \($0.url?.path ?? "")" } == ["GET /v1/challenge", "POST /v1/feedback"])
    let post = requests[1]
    #expect(post.value(forHTTPHeaderField: "Compass-Challenge") == "abc123")
    let nonce = try #require(post.value(forHTTPHeaderField: "Compass-Nonce").flatMap(UInt64.init))
    #expect(ProofOfWork.verify(challenge: "abc123", bits: 8, nonce: nonce))
    #expect(post.value(forHTTPHeaderField: "Content-Type")?.hasPrefix("multipart/form-data; boundary=") == true)
    #expect(post.value(forHTTPHeaderField: "Cookie") == nil)
    let body = String(decoding: StubServer.bodies[1], as: UTF8.self)
    #expect(body.contains("name=\"report\""))
    #expect(body.contains("name=\"screenshot\"; filename=\"screenshot.png\"\r\nContent-Type: image/png"))
  }

  @Test func aRefusedPingIsFalse() async {
    let config = URLSessionConfiguration.ephemeral
    config.protocolClasses = [StubServer.self]
    let server = ReportsServer(baseURL: URL(string: "https://reports.test")!, session: URLSession(configuration: config))
    StubServer.reset(pingStatus: 400)
    #expect(!(await server.sendPing(Data("{}".utf8))))
    StubServer.reset(pingStatus: 200)
    #expect(await server.sendPing(Data("{}".utf8)))
  }

  @Test func serverURLs() {
    #expect(ReportsServer.url(debug: false, override: nil) == ReportsServer.releaseURL)
    #expect(ReportsServer.url(debug: true, override: nil) == ReportsServer.stagingURL)
    #expect(ReportsServer.url(debug: true, override: "http://localhost:8787").absoluteString == "http://localhost:8787")
    #expect(ReportsServer.url(debug: false, override: "not a url") == ReportsServer.releaseURL)
  }
}

final class StubServer: URLProtocol, @unchecked Sendable {
  nonisolated(unsafe) static var requests: [URLRequest] = []
  nonisolated(unsafe) static var bodies: [Data] = []
  nonisolated(unsafe) static var pingStatus = 200

  static func reset(pingStatus: Int = 200) {
    requests = []
    bodies = []
    self.pingStatus = pingStatus
  }

  override class func canInit(with request: URLRequest) -> Bool { true }
  override class func canonicalRequest(for request: URLRequest) -> URLRequest { request }

  override func startLoading() {
    Self.requests.append(request)
    Self.bodies.append(request.httpBody ?? request.httpBodyStream.map(Self.read) ?? Data())
    let (status, body): (Int, Data) =
      switch request.url?.path {
      case "/v1/challenge": (200, Data("{\"challenge\":\"abc123\",\"bits\":8}".utf8))
      case "/v1/ping": (Self.pingStatus, Data("{\"ok\":true}".utf8))
      default: (200, Data("{\"ok\":true}".utf8))
      }
    let response = HTTPURLResponse(url: request.url!, statusCode: status, httpVersion: "HTTP/1.1", headerFields: nil)!
    client?.urlProtocol(self, didReceive: response, cacheStoragePolicy: .notAllowed)
    client?.urlProtocol(self, didLoad: body)
    client?.urlProtocolDidFinishLoading(self)
  }

  override func stopLoading() {}

  private static func read(_ stream: InputStream) -> Data {
    stream.open()
    defer { stream.close() }
    var data = Data()
    var buffer = [UInt8](repeating: 0, count: 4096)
    while stream.hasBytesAvailable {
      let count = stream.read(&buffer, maxLength: buffer.count)
      if count <= 0 { break }
      data.append(buffer, count: count)
    }
    return data
  }
}
