// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassCrypto
import CompassModel
@testable import CompassSync
import Foundation
import SyncProto
import Testing

/// A device with several profiles on one chain (docs/design/ios.md, "M8"):
/// one SpaceStore and SpaceDirectory, and per profile account an engine,
/// a spaces bridge, history and passwords. "" is the home account.
@MainActor
final class ProfilesDevice {
  struct Account {
    let engine: SyncEngine
    let spaces: CompassSpacesBridge
    let visits: HistoryBridge
    let directives: HistoryDeleteDirectivesBridge
    let passwords: PasswordsBridge
    let passwordStore: MemoryPasswordStore
  }

  let store = SpaceStore()
  let directory: SpaceDirectory
  let history = try! HistoryStore()
  let chain: Chain
  let server: URL
  let first: Bool
  private(set) var accounts: [String: Account] = [:]

  init(server: URL, chain: Chain, first: Bool) async {
    self.server = server
    self.chain = chain
    self.first = first
    directory = SpaceDirectory(store: store)
    await addAccount("")
  }

  /// Starts a profile's account (empty: the home's). `createChainIfEmpty`
  /// defaults to `first`.
  func addAccount(_ profile: String, createChainIfEmpty: Bool? = nil) async {
    guard accounts[profile] == nil else { return }
    let metadata = SyncMetadata()
    let engine = SyncEngine(
      connection: HTTPSyncConnection(
        serverURL: server, cacheGUID: metadata.cacheGUID, authKey: chain.authKey(profileUUID: profile)),
      passphrase: chain.passphrase(profileUUID: profile), store: MemorySyncMetadataStore(metadata),
      createChainIfEmpty: createChainIfEmpty ?? first)
    let passwordStore = MemoryPasswordStore()
    let account = Account(
      engine: engine,
      spaces: CompassSpacesBridge(directory: directory, profile: profile, engine: engine, mirrorURL: nil),
      visits: HistoryBridge(history: history, engine: engine, profile: profile),
      directives: HistoryDeleteDirectivesBridge(history: history, engine: engine, profile: profile),
      passwords: PasswordsBridge(store: passwordStore, engine: engine), passwordStore: passwordStore)
    for bridge: any DataTypeBridge in [account.spaces, account.visits, account.directives, account.passwords] {
      await engine.register(bridge)
    }
    accounts[profile] = account
  }

  /// Starts the account of every chain profile the home account lists, as
  /// the app does.
  func addListedProfiles() async {
    for p in directory.profiles where p.uuid != store.homeProfileUUID { await addAccount(p.uuid) }
  }

  /// One cycle per account, the home's first unless `order` says otherwise.
  func sync(order: [String]? = nil) async throws {
    for profile in order ?? ([""] + accounts.keys.filter { !$0.isEmpty }.sorted()) {
      guard let a = accounts[profile] else { continue }
      await a.spaces.flush()
      try await a.engine.sync()
      await a.spaces.flush()
      if await a.engine.hasPendingChanges { try await a.engine.sync() }
    }
  }

  /// One cycle of every account as the app runs it (SyncController): an
  /// account that fails doesn't stop the others, and the home's decides.
  func cycle() async -> SyncOutcome {
    var results: [String: SyncOutcome.AccountResult] = [:]
    for profile in [""] + accounts.keys.filter({ !$0.isEmpty }).sorted() {
      guard let a = accounts[profile] else { continue }
      do {
        await a.spaces.flush()
        try await a.engine.sync()
        await a.spaces.flush()
        if await a.engine.hasPendingChanges { try await a.engine.sync() }
        results[profile] = .synced
      } catch SyncEngineError.chainNotStarted {
        results[profile] = .notStarted
      } catch {
        results[profile] = .failed("\(error)")
      }
    }
    return SyncOutcome(results: results)
  }

  func syncUntilQuiet() async throws {
    for _ in 0..<3 {
      try await sync()
      var pending = false
      for a in accounts.values where await a.engine.hasPendingChanges { pending = true }
      if !pending { return }
    }
  }

  /// "The Mac" writes the chain's profile list into the home account.
  func publishProfiles(_ profiles: [ChainProfile]) async {
    for p in profiles {
      var e = SyncPb_EntitySpecifics()
      e.compassSpaces.profile.uuid = p.uuid
      e.compassSpaces.profile.name = p.name
      if p.home { e.compassSpaces.profile.home = true }
      await accounts[""]!.engine.put(.compassSpaces, tag: p.uuid, specifics: e)
    }
  }

  func space(_ name: String) -> Space { store.spaces.first { $0.name == name }! }

  /// Spaces (with profile) and their entries, for comparing two devices.
  var outline: String {
    func line(_ n: SidebarNode, _ depth: Int) -> [String] {
      [String(repeating: "  ", count: depth) + "\(n.displayTitle) \(n.url)"] + n.children.flatMap { line($0, depth + 1) }
    }
    var out: [String] = []
    for root in store.favoritesRoots where !root.children.isEmpty {
      out.append("favorites of \(store.profile(of: root))")
      out += root.children.flatMap { line($0, 1) }
    }
    for s in store.spaces {
      out.append("space \(s.name) profile \(s.profileUUID)")
      for root in [s.pinned, s.today] { out += root.children.flatMap { line($0, 1) } }
    }
    return out.joined(separator: "\n")
  }
}

@Suite(.enabled(if: TestServer.available, "set COMPASS_SYNC_SERVER to the server binary"), .serialized)
@MainActor
struct ProfilesServerTests {
  let chain = try! Chain(seed: Chain.generateSeed())
  let home = "2b5c3e1a-0000-4000-8000-00000000000a"
  let work = "2b5c3e1a-0000-4000-8000-00000000000b"

  /// The Mac: Home profile with "Personal" and "Side", Work with "Work",
  /// in the switcher as Personal, Work, Side; favorites in both.
  func makeMac(_ server: TestServer) async throws -> ProfilesDevice {
    let mac = await ProfilesDevice(server: server.url, chain: chain, first: true)
    await mac.addAccount(work)
    mac.store.homeProfileUUID = home
    try await mac.sync()
    await mac.publishProfiles([
      ChainProfile(uuid: home, name: "Personal", home: true), ChainProfile(uuid: work, name: "Work"),
    ])
    let personal = mac.store.addSpace(name: "Personal", theme: SpaceTheme(.green), profile: home)
    mac.store.addTab(url: "https://news.example/", title: "News", to: personal.pinned)
    let w = mac.store.addSpace(name: "Work", theme: SpaceTheme(.purple), profile: work)
    let folder = mac.store.addFolder(name: "Projects", to: w.pinned)!
    mac.store.addTab(url: "https://git.example/", title: "Git", to: folder)
    mac.store.addTab(url: "https://chat.example/", title: "Chat", to: w.today)
    let side = mac.store.addSpace(name: "Side", theme: SpaceTheme(.orange), profile: home)
    mac.store.addTab(url: "https://side.example/", title: "Side project", to: side.pinned)
    mac.store.addTab(url: "https://mail.example/", title: "Mail", to: mac.store.favorites(forProfile: home))
    mac.store.addTab(url: "https://jira.example/", title: "Jira", to: mac.store.favorites(forProfile: work))
    try await mac.syncUntilQuiet()
    return mac
  }

  /// A phone joining by recovery code: the home account first, then the
  /// accounts its profile list names.
  func joinPhone(_ server: TestServer) async throws -> ProfilesDevice {
    let phone = await ProfilesDevice(server: server.url, chain: chain, first: false)
    try await phone.sync()
    #expect(phone.directory.profiles.map(\.name) == ["Personal", "Work"])
    #expect(phone.store.homeProfileUUID == home)
    await phone.addListedProfiles()
    try await phone.syncUntilQuiet()
    return phone
  }

  @Test func everyProfilesSpacesInOneOrder() async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)

    #expect(phone.store.spaces.map(\.name) == ["Personal", "Work", "Side"])
    #expect(phone.space("Work").profileUUID == work)
    #expect(phone.space("Side").profileUUID == home)
    #expect(phone.outline == mac.outline, "\n\(phone.outline)\n---\n\(mac.outline)")
    #expect(phone.store.favorites(for: phone.space("Work")).children.map(\.title) == ["Jira"])
    #expect(phone.store.favorites(for: phone.space("Side")).children.map(\.title) == ["Mail"])
    // The Mac's home account holds no Work entity and vice versa.
    let macWork = mac.accounts[work]!.engine
    let macHome = mac.accounts[""]!.engine
    #expect(await macWork.knownTags(.compassSpaces).contains(phone.space("Work").id))
    #expect(await !macHome.knownTags(.compassSpaces).contains(phone.space("Work").id))

    // Nothing to commit afterwards on either side (no echo).
    try await phone.sync()
    for a in phone.accounts.values { #expect(await a.engine.hasPendingChanges == false) }
  }

  @Test func phoneEditsGoToTheirProfilesAccount() async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)

    let phoneWork = phone.space("Work")
    phone.store.renameSpace(phoneWork, to: "Job")
    let tab = phone.store.addTab(url: "https://ci.example/", title: "CI", to: phoneWork.pinned)!
    let fav = phone.store.addTab(url: "https://wiki.example/", title: "Wiki", to: phone.store.favorites(for: phoneWork))!
    let personalTab = phone.store.addTab(url: "https://bank.example/", title: "Bank", to: phone.space("Personal").pinned)!
    // A space made from a Work space is Work's; Side moves between
    // Personal and Job (positions across accounts).
    let made = phone.store.addSpace(name: "Clients", profile: phoneWork.profileUUID)
    phone.store.moveSpace(phone.space("Side"), to: 1)
    try await phone.syncUntilQuiet()

    let phoneWorkEngine = phone.accounts[work]!.engine
    let phoneHomeEngine = phone.accounts[""]!.engine
    for id in [phoneWork.id, tab.id, fav.id, made.id] {
      #expect(await phoneWorkEngine.knownTags(.compassSpaces).contains(id))
      #expect(await !phoneHomeEngine.knownTags(.compassSpaces).contains(id))
    }
    #expect(await phoneHomeEngine.knownTags(.compassSpaces).contains(personalTab.id))
    #expect(await !phoneWorkEngine.knownTags(.compassSpaces).contains(personalTab.id))

    try await mac.syncUntilQuiet()
    #expect(mac.store.spaces.map(\.name) == ["Personal", "Side", "Job", "Clients"])
    #expect(mac.space("Clients").profileUUID == work)
    #expect(mac.outline == phone.outline, "\n\(mac.outline)\n---\n\(phone.outline)")
  }

  /// A space moved Work → Home on the Mac: its Work account deletes it, the
  /// Home account creates it under the same IDs. The phone gets the two in
  /// either order.
  @Test(arguments: [true, false])
  func spaceMovedBetweenProfiles(createFirst: Bool) async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)

    let macWork = mac.space("Work")
    let ids = Set([macWork.id] + macWork.allNodes.map(\.id))
    mac.store.setProfile(macWork, to: home)
    try await mac.syncUntilQuiet()
    #expect(await mac.accounts[work]!.engine.knownTags(.compassSpaces).isDisjoint(with: ids))
    #expect(await mac.accounts[""]!.engine.knownTags(.compassSpaces).isSuperset(of: ids))

    // Create first: the home account (it adopts the space with its
    // entries). Delete first: the Work account (it goes, then comes back).
    try await phone.sync(order: createFirst ? ["", work] : [work, ""])
    if !createFirst {
      try await phone.sync(order: [""])
    }
    try await phone.syncUntilQuiet()
    #expect(phone.store.spaces.map(\.name) == ["Personal", "Work", "Side"])
    #expect(phone.space("Work").profileUUID == home)
    #expect(Set([phone.space("Work").id] + phone.space("Work").allNodes.map(\.id)) == ids)
    #expect(await phone.accounts[work]!.engine.knownTags(.compassSpaces).isDisjoint(with: ids))
    #expect(await phone.accounts[""]!.engine.knownTags(.compassSpaces).isSuperset(of: ids))
    #expect(phone.outline == mac.outline, "\n\(phone.outline)\n---\n\(mac.outline)")

    // And back, from the phone this time.
    phone.store.setProfile(phone.space("Work"), to: work)
    try await phone.syncUntilQuiet()
    try await mac.syncUntilQuiet()
    #expect(mac.space("Work").profileUUID == work)
    #expect(await mac.accounts[""]!.engine.knownTags(.compassSpaces).isDisjoint(with: ids))
    #expect(mac.outline == phone.outline, "\n\(mac.outline)\n---\n\(phone.outline)")
  }

  /// A favorite only Side shows (favorite_space_uuid) goes with it Home →
  /// Work and back; the phone gets the two accounts in either order.
  @Test(arguments: [true, false])
  func aSpacesFavoritesMoveWithIt(createFirst: Bool) async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)
    func shown(_ device: ProfilesDevice, _ space: String) -> [String] {
      device.store.shownFavorites(for: device.space(space)).map(\.title)
    }

    mac.store.favoritesPerSpace = true
    phone.store.favoritesPerSpace = true
    let own = mac.store.addFavorite(url: "https://own.example/", title: "Own", in: mac.space("Side"))!
    try await mac.syncUntilQuiet()
    try await phone.syncUntilQuiet()
    #expect(shown(phone, "Side") == ["Mail", "Own"] && shown(phone, "Personal") == ["Mail"])

    mac.store.setProfile(mac.space("Side"), to: work)
    try await mac.syncUntilQuiet()
    try await phone.sync(order: createFirst ? [work, ""] : ["", work])
    try await phone.syncUntilQuiet()
    #expect(shown(phone, "Side") == ["Jira", "Own"])
    #expect(shown(phone, "Work") == ["Jira"] && shown(phone, "Personal") == ["Mail"])
    #expect(await phone.accounts[work]!.engine.knownTags(.compassSpaces).contains(own.id))
    #expect(await !phone.accounts[""]!.engine.knownTags(.compassSpaces).contains(own.id))
    #expect(phone.outline == mac.outline, "\n\(phone.outline)\n---\n\(mac.outline)")

    // And back, from the phone this time.
    phone.store.setProfile(phone.space("Side"), to: home)
    try await phone.syncUntilQuiet()
    try await mac.syncUntilQuiet()
    #expect(shown(mac, "Side") == ["Mail", "Own"] && shown(mac, "Work") == ["Jira"])
    #expect(await !mac.accounts[work]!.engine.knownTags(.compassSpaces).contains(own.id))
    #expect(mac.outline == phone.outline, "\n\(mac.outline)\n---\n\(phone.outline)")
  }

  @Test func passwordsAndHistoryStayInTheirProfile() async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    await mac.accounts[work]!.passwords.save(
      origin: "https://jira.example/login", signonRealm: "https://jira.example/", username: "matteo",
      password: "work-secret")
    try await mac.syncUntilQuiet()
    let phone = try await joinPhone(server)
    #expect(phone.accounts[work]!.passwordStore.all().map(\.password) == ["work-secret"])
    #expect(phone.accounts[""]!.passwordStore.all().isEmpty)

    // Visits go to the account of the entry's profile.
    await phone.accounts[work]!.visits.record(url: "https://jira.example/browse/1", title: "Ticket")
    await phone.accounts[""]!.visits.record(url: "https://news.example/today", title: "Today")
    try await phone.syncUntilQuiet()
    try await mac.syncUntilQuiet()
    #expect(mac.history.search("ticket").map(\.url) == ["https://jira.example/browse/1"])
    #expect(mac.history.count(profile: work) == 1)
    #expect(mac.history.count(profile: "") == 1)
    // A directive in Work clears Work's history only.
    await mac.accounts[work]!.directives.deleteHistory(from: Date(timeIntervalSince1970: 0), to: Date())
    try await mac.syncUntilQuiet()
    try await phone.syncUntilQuiet()
    #expect(phone.history.count(profile: work) == 0)
    #expect(phone.history.count(profile: "") == 1)

    // Nothing readable on the server: names, URLs, passwords.
    let db = try Data(contentsOf: server.directory.appendingPathComponent("sync.db"))
    let wal = (try? Data(contentsOf: server.directory.appendingPathComponent("sync.db-wal"))) ?? Data()
    for text in ["work-secret", "jira.example", "git.example", "Projects", "Personal", "news.example", home, work] {
      #expect((db + wal).range(of: Data(text.utf8)) == nil, "\(text) on the server")
    }
  }

  /// The Mac makes a profile after the phone joined (a new profile for a
  /// space), and its account doesn't run until the Mac restarts. A phone
  /// that doesn't start accounts (TestFlight 1739 and before) finds it
  /// without a NIGORI: that profile waits, and the rest syncs on. Once the
  /// Mac starts it, its spaces arrive.
  @Test func aProfileAddedAfterTheMacStartsLater() async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)
    let studio = "2b5c3e1a-0000-4000-8000-00000000000c"

    // The Mac's home lists the new profile; its account isn't running.
    await mac.publishProfiles([ChainProfile(uuid: studio, name: "Studio")])
    try await mac.syncUntilQuiet()
    var outcome = await phone.cycle()
    #expect(phone.directory.profiles.map(\.name) == ["Personal", "Studio", "Work"])
    await phone.addListedProfiles()
    #expect(phone.accounts[studio] != nil)
    let phoneTab = phone.store.addTab(url: "https://bank.example/", title: "Bank", to: phone.space("Personal").pinned)!
    outcome = await phone.cycle()
    #expect(outcome.failure == nil)
    #expect(outcome.profileProblems == [studio: SyncOutcome.waitingMessage])
    // The home and Work accounts still sync both ways.
    let macTab = mac.store.addTab(url: "https://git.example/pr", title: "PR", to: mac.space("Work").pinned)!
    try await mac.syncUntilQuiet()
    outcome = await phone.cycle()
    #expect(outcome.failure == nil)
    #expect(phone.space("Work").allNodes.contains { $0.id == macTab.id })
    #expect(mac.space("Personal").allNodes.contains { $0.id == phoneTab.id })

    // The Mac restarts: Studio's account starts, with a space.
    await mac.addAccount(studio, createChainIfEmpty: true)
    let s = mac.store.addSpace(name: "Studio", theme: SpaceTheme(.red), profile: studio)
    mac.store.addTab(url: "https://studio.example/", title: "Studio", to: s.pinned)
    try await mac.syncUntilQuiet()
    outcome = await phone.cycle()
    _ = await phone.cycle()
    #expect(outcome == SyncOutcome())
    #expect(phone.space("Studio").profileUUID == studio)
    #expect(phone.outline == mac.outline, "\n\(phone.outline)\n---\n\(mac.outline)")
  }

  /// The same with a phone that starts any account without a NIGORI (as
  /// the app does since 1815): it sets the profile's passphrase first, and
  /// the Mac's profile takes it when it starts.
  @Test func aProfileThePhoneStartsFirst() async throws {
    let server = try await TestServer()
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)
    let studio = "2b5c3e1a-0000-4000-8000-00000000000c"
    await mac.publishProfiles([ChainProfile(uuid: studio, name: "Studio")])
    try await mac.syncUntilQuiet()
    _ = await phone.cycle()
    await phone.addAccount(studio, createChainIfEmpty: true)
    #expect(await phone.cycle() == SyncOutcome())

    await mac.addAccount(studio, createChainIfEmpty: true)
    let s = mac.store.addSpace(name: "Studio", theme: SpaceTheme(.red), profile: studio)
    mac.store.addTab(url: "https://studio.example/", title: "Studio", to: s.pinned)
    try await mac.syncUntilQuiet()
    #expect(await phone.cycle() == SyncOutcome())
    _ = await phone.cycle()
    #expect(phone.space("Studio").profileUUID == studio)
    #expect(phone.outline == mac.outline, "\n\(phone.outline)\n---\n\(mac.outline)")
  }

  /// A private server (COMPASS_SYNC_ALLOWED_CHAINS lists the chain only):
  /// a profile the Mac adds later is its own account, refused (401) until
  /// it's linked from the chain's (`AccountLinker`); then it syncs. A chain
  /// that isn't listed can't link anything.
  @Test func aPrivateServerLetsLinkedProfilesIn() async throws {
    let server = try await TestServer(environment: ["COMPASS_SYNC_ALLOWED_CHAINS": chain.chainID])
    // The Mac links its Work account first, or the server refuses it.
    #expect(await AccountLinker(serverURL: server.url).link(chain: chain, profileUUID: work) == .linked)
    let mac = try await makeMac(server)
    let phone = try await joinPhone(server)
    #expect(phone.space("Work").profileUUID == work)

    let studio = "2b5c3e1a-0000-4000-8000-00000000000c"
    await mac.publishProfiles([ChainProfile(uuid: studio, name: "Studio")])
    await mac.addAccount(studio, createChainIfEmpty: true)
    let s = mac.store.addSpace(name: "Studio", theme: SpaceTheme(.red), profile: studio)
    mac.store.addTab(url: "https://studio.example/", title: "Studio", to: s.pinned)
    // Not linked yet: refused, the rest syncs.
    var outcome = await mac.cycle()
    #expect(outcome.failure == nil)
    #expect(outcome.profileProblems[studio]?.contains("401") == true, "\(outcome)")

    // A chain the server doesn't list can't link it.
    let stranger = try Chain(seed: Chain.generateSeed())
    #expect(await AccountLinker(serverURL: server.url).link(chain: stranger, profileUUID: studio) == .refused)

    // The phone links it (as SyncController does on a 401); then both sync.
    #expect(await AccountLinker(serverURL: server.url).link(chain: chain, profileUUID: studio) == .linked)
    outcome = await mac.cycle()
    #expect(outcome == SyncOutcome(), "\(outcome)")
    _ = await phone.cycle()
    await phone.addListedProfiles()
    _ = await phone.cycle()
    outcome = await phone.cycle()
    #expect(outcome == SyncOutcome(), "\(outcome)")
    #expect(phone.space("Studio").profileUUID == studio)
    #expect(phone.outline == mac.outline, "\n\(phone.outline)\n---\n\(mac.outline)")
  }
}
