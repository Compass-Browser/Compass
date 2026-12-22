// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassBoosts
import CompassClaude
import CompassOnDevice
import Foundation
import Observation

/// Settings → AI (docs/design/claude.md, "iOS"): the API key, kept in
/// this device's Keychain only (not shared with the extensions, never in
/// iCloud), and the rest in UserDefaults: the endpoint, its auth style, the
/// model and the whole-browser permission. No key ships with Compass.
///
/// The provider (docs/design/ai-providers.md) picks which key, base URL and
/// models are in use: each provider keeps its own, Anthropic's under the
/// keys it always had, another's with `.<provider>` after them.
@MainActor
@Observable
final class ClaudeSettings {
  static let shared = ClaudeSettings()

  private let defaults = UserDefaults.standard

  /// Who answers: Anthropic unless the user picked another.
  var provider: AIProvider {
    didSet {
      guard provider != oldValue else { return }
      defaults.set(provider.rawValue, forKey: "AIProvider")
      load()
      revision += 1
    }
  }

  /// A provider's Keychain account: Anthropic's is the one it always had.
  private static func keyAccount(_ provider: AIProvider) -> String {
    provider == .anthropic ? "claude-api-key" : "ai-api-key-\(provider.rawValue)"
  }

  /// A per-provider setting's UserDefaults key: Anthropic's as it always
  /// was, another's with its name after it.
  private func key(_ base: String) -> String {
    provider == .anthropic ? base : base + "." + provider.rawValue
  }

  /// "sk-ant-…a1b2" for a saved key; nil without one.
  private(set) var keyHint: String?
  /// What requests go with is there: a key, or the ChatGPT sign-in.
  var hasKey: Bool { keyHint != nil || usesChatGPT }

  /// Sign in with ChatGPT (docs/design/ai-providers.md): the user's plan
  /// instead of an OpenAI key.
  let chatGPT = ClaudeSettings.makeChatGPTAccount()
  /// OpenAI's requests go on the user's ChatGPT plan: the key isn't used,
  /// but kept.
  var usesChatGPT: Bool { provider == .openAI && chatGPT.isSignedIn }

  private static func makeChatGPTAccount() -> ChatGPTAccount {
    var server = ChatGPTOAuth.Server.openAI
    #if DEBUG
      // -CompassChatGPTServer http://127.0.0.1:8123: a test server.
      if let base = UserDefaults.standard.string(forKey: "CompassChatGPTServer").flatMap(URL.init(string:)) {
        server = .init(
          authorize: base.appending(path: "authorize"), token: base.appending(path: "token"),
          discovery: base.appending(path: "discovery"))
      }
    #endif
    return ChatGPTAccount(store: .init(read: { Keychain.data($0) }, write: { Keychain.set($0, $1) }), server: server)
  }

  /// Signs in, with the page `open` shows until this returns; then OpenAI
  /// is the provider, with the plan's models. nil once signed in, else why
  /// not (empty: canceled).
  func signInWithChatGPT(open: (URL) -> Void) async -> String? {
    if let error = await chatGPT.signIn(open: open) { return error }
    provider = .openAI
    revision += 1
    if let endpoint, case .success(let listed) = await ClaudeClient.models(endpoint: endpoint), !listed.isEmpty,
      usesChatGPT
    {
      models = listed
    }
    return nil
  }

  /// Whether OpenAI confirmed revoking it; signed out here either way.
  func signOutOfChatGPT() async -> Bool {
    async let revoked = chatGPT.signOut()
    revision += 1
    if provider == .openAI { models = provider.knownModels }
    return await revoked
  }

  /// As typed; empty is the Claude API (`ClaudeEndpoint.parseBaseURL`).
  var baseURLText: String { didSet { defaults.set(baseURLText, forKey: key("ClaudeBaseURL")) } }
  var authStyle: ClaudeAuthStyle { didSet { defaults.set(authStyle.rawValue, forKey: "ClaudeAuthStyle") } }
  var model: String { didSet { defaults.set(model, forKey: key("ClaudeModel")) } }
  /// "Let AI use the whole browser" (off by default; the tab tools come
  /// with I4).
  var browserScope: Bool { didSet { defaults.set(browserScope, forKey: "ClaudeBrowserScope") } }
  /// "Accept the Risks of Subscription Tokens": a token from `claude
  /// setup-token` may be the key (ClaudeEndpoint.isOAuthToken).
  var acceptTokenRisks: Bool {
    didSet {
      defaults.set(acceptTokenRisks, forKey: "ClaudeAcceptTokenRisks")
      revision += 1
    }
  }
  /// "Use Memory": what Claude saved goes into each new chat (on by
  /// default; docs/design/claude.md, "Memory").
  var memoryEnabled: Bool { didSet { defaults.set(memoryEnabled, forKey: "ClaudeMemoryEnabled") } }
  /// "Let AI Save Memories": the memory tools are sent.
  var memorySave: Bool { didSet { defaults.set(memorySave, forKey: "ClaudeMemorySave") } }
  /// "Let AI Use Developer Tools" (off by default; docs/design/claude.md,
  /// "Developer tools", iOS): the devtools tools are sent and work, the
  /// pages record their requests, and the profiles' connections go through
  /// Compass's local proxy (DevToolsNetwork).
  var devtools: Bool {
    didSet {
      defaults.set(devtools, forKey: "ClaudeDevTools")
      NotificationCenter.default.post(name: .claudeDevToolsChanged, object: nil)
    }
  }
  /// "Let AI Make Boosts" (off by default; docs/design/boosts.md): the
  /// Boost tools are sent and work. Boosts made by hand don't need it.
  var boosts: Bool { didSet { defaults.set(boosts, forKey: BoostTools.settingKey) } }
  /// Settings → AI → Files: what the file tools may do (off by
  /// default; docs/design/claude.md, "Files").
  var fileAccess: ClaudeFileAccess { didSet { defaults.set(fileAccess.rawValue, forKey: "ClaudeFilesAccess") } }
  /// The picked folder's name; nil without one (Save Files then uses the
  /// app's Downloads folder).
  private(set) var folderName: String?
  /// The picked folder, as a security-scoped bookmark.
  private var folderBookmark: Data? {
    didSet { defaults.set(folderBookmark, forKey: "ClaudeFilesFolder") }
  }
  /// "Name Link Folders" (off by default; docs/design/ai-sidebar.md) and
  /// the model it asks. Each Claude feature in the sidebar has its own
  /// switch and model; the keys are the desktop's pref names.
  var nameLinkFolders: Bool {
    didSet { defaults.set(nameLinkFolders, forKey: ClaudeQuick.nameLinkFoldersKey) }
  }
  var nameLinkFoldersModel: String {
    didSet { defaults.set(nameLinkFoldersModel, forKey: key(ClaudeQuick.nameLinkFoldersModelKey)) }
  }
  /// "Tidy Today" (off by default) and the model it asks.
  var tidyToday: Bool {
    didSet { defaults.set(tidyToday, forKey: ClaudeQuick.tidyTodayKey) }
  }
  var tidyTodayModel: String {
    didSet { defaults.set(tidyTodayModel, forKey: key(ClaudeQuick.tidyTodayModelKey)) }
  }
  /// "Shorter Tab Titles" (off by default) and the model it asks.
  var shortTabTitles: Bool {
    didSet { defaults.set(shortTabTitles, forKey: ClaudeQuick.shortTabTitlesKey) }
  }
  var shortTabTitlesModel: String {
    didSet { defaults.set(shortTabTitlesModel, forKey: key(ClaudeQuick.shortTabTitlesModelKey)) }
  }
  /// "Answer Questions in the Command Bar" (off by default) and the model
  /// it asks.
  var commandBarAsk: Bool {
    didSet { defaults.set(commandBarAsk, forKey: ClaudeQuick.commandBarAskKey) }
  }
  var commandBarAskModel: String {
    didSet { defaults.set(commandBarAskModel, forKey: key(ClaudeQuick.commandBarAskModelKey)) }
  }
  /// "Answer With" (off by default; docs/design/ai-sidebar.md, "On this
  /// device"): Apple Intelligence answers Name Link Folders, Tidy Today and
  /// Shorter Tab Titles instead of the chat's provider.
  var sidebarOnDevice: Bool {
    didSet { defaults.set(sidebarOnDevice, forKey: ClaudeQuick.sidebarOnDeviceKey) }
  }
  /// Whether Apple Intelligence can answer now; asked again by
  /// `refreshOnDevice()` (the settings, each time they show).
  private(set) var onDeviceAvailability = OnDeviceModel.availability
  /// Whether to offer "Answer With": a device that can run Apple
  /// Intelligence (or one where it's already chosen).
  var offersOnDevice: Bool { onDeviceAvailability != .unsupported || sidebarOnDevice }

  func refreshOnDevice() { onDeviceAvailability = OnDeviceModel.availability }

  /// Whether a sidebar feature's switch can be on: what answers it can.
  func isReady(_ feature: String) -> Bool {
    if sidebarOnDevice && ClaudeQuick.onDeviceFeatures.contains(feature) {
      return onDeviceAvailability == .available
    }
    return isSetUp
  }

  /// What a feature that isn't ready says.
  func notReadyText(_ feature: String) -> String {
    if sidebarOnDevice && ClaudeQuick.onDeviceFeatures.contains(feature) {
      return onDeviceAvailability.reason ?? ""
    }
    return String(
      localized: "Needs AI set up: save an API key (or a server) above.",
      comment: "Settings → AI: why a sidebar feature is off.")
  }

  /// What "Test connection" listed, else the known models.
  var models: [ClaudeModel] = ClaudeModel.known

  /// Bumped when the key or endpoint changes: replies in flight stop.
  private(set) var revision = 0

  private init() {
    let provider = UserDefaults.standard.string(forKey: "AIProvider").flatMap(AIProvider.init(rawValue:)) ?? .anthropic
    self.provider = provider
    // Set again by load(), for the provider.
    baseURLText = ""
    model = ""
    nameLinkFoldersModel = ""
    tidyTodayModel = ""
    shortTabTitlesModel = ""
    commandBarAskModel = ""
    authStyle = defaults.string(forKey: "ClaudeAuthStyle").flatMap(ClaudeAuthStyle.init(rawValue:)) ?? .apiKey
    browserScope = defaults.bool(forKey: "ClaudeBrowserScope")
    acceptTokenRisks = defaults.bool(forKey: "ClaudeAcceptTokenRisks")
    memoryEnabled = defaults.object(forKey: "ClaudeMemoryEnabled") as? Bool ?? true
    memorySave = defaults.object(forKey: "ClaudeMemorySave") as? Bool ?? true
    devtools = defaults.bool(forKey: "ClaudeDevTools")
    boosts = defaults.bool(forKey: BoostTools.settingKey)
    nameLinkFolders = defaults.bool(forKey: ClaudeQuick.nameLinkFoldersKey)
    tidyToday = defaults.bool(forKey: ClaudeQuick.tidyTodayKey)
    shortTabTitles = defaults.bool(forKey: ClaudeQuick.shortTabTitlesKey)
    commandBarAsk = defaults.bool(forKey: ClaudeQuick.commandBarAskKey)
    sidebarOnDevice = defaults.bool(forKey: ClaudeQuick.sidebarOnDeviceKey)
    fileAccess = ClaudeFileAccess(rawValue: defaults.integer(forKey: "ClaudeFilesAccess")) ?? .off
    folderBookmark = defaults.data(forKey: "ClaudeFilesFolder")
    folderName = folderBookmark.flatMap(Self.resolve)?.url.lastPathComponent
    load()
  }

  /// The provider's key, base URL and models (each provider keeps its own).
  private func load() {
    baseURLText = defaults.string(forKey: key("ClaudeBaseURL")) ?? ""
    model = defaults.string(forKey: key("ClaudeModel")) ?? provider.defaultModel
    let quick = provider == .anthropic ? ClaudeQuick.defaultModel : provider.defaultQuickModel
    let ask = provider == .anthropic ? ClaudeQuick.defaultAskModel : provider.defaultAskModel
    nameLinkFoldersModel = defaults.string(forKey: key(ClaudeQuick.nameLinkFoldersModelKey)) ?? quick
    tidyTodayModel = defaults.string(forKey: key(ClaudeQuick.tidyTodayModelKey)) ?? quick
    shortTabTitlesModel = defaults.string(forKey: key(ClaudeQuick.shortTabTitlesModelKey)) ?? quick
    commandBarAskModel = defaults.string(forKey: key(ClaudeQuick.commandBarAskModelKey)) ?? ask
    keyHint = storedKey.map(ClaudeEndpoint.keyHint)
    models = provider.knownModels
  }

  /// A sidebar feature's model: its own, else (empty, "Same as Chat") the
  /// chat's.
  func featureModel(_ chosen: String) -> String { chosen.isEmpty ? model : chosen }

  // MARK: Files

  /// Save Files' folder without a picked one: Compass's Downloads (in
  /// Files, On My iPhone › Compass › Downloads), as the desktop's.
  static var documents: URL { Downloads.folderURL }
  static let documentsName = "Downloads"

  /// Keeps a folder from the document picker (its access already started
  /// by the picker): false if it can't be kept.
  @discardableResult
  func setFolder(_ url: URL) -> Bool {
    let accessing = url.startAccessingSecurityScopedResource()
    defer { if accessing { url.stopAccessingSecurityScopedResource() } }
    guard let bookmark = try? url.bookmarkData(options: [], includingResourceValuesForKeys: nil, relativeTo: nil)
    else { return false }
    folderBookmark = bookmark
    folderName = url.lastPathComponent
    return true
  }

  func clearFolder() {
    folderBookmark = nil
    folderName = nil
  }

  private static func resolve(_ bookmark: Data) -> (url: URL, stale: Bool)? {
    var stale = false
    guard let url = try? URL(resolvingBookmarkData: bookmark, options: [], relativeTo: nil, bookmarkDataIsStale: &stale)
    else { return nil }
    return (url, stale)
  }

  /// A folder the file tools work in, opened until `close()`.
  struct OpenFolder {
    let url: URL
    let name: String
    let path: String
    fileprivate let scoped: Bool
    func close() { if scoped { url.stopAccessingSecurityScopedResource() } }
  }

  /// The folder for `access`, opened: the picked one, else (Save Files)
  /// the app's Documents. nil when there's none to use; a bookmark that no
  /// longer resolves is dropped, so settings ask for a folder again.
  func openFolder(for access: ClaudeFileAccess) -> OpenFolder? {
    guard access != .off else { return nil }
    if let bookmark = folderBookmark {
      guard let resolved = Self.resolve(bookmark) else {
        clearFolder()
        return access == .save ? documentsFolder : nil
      }
      let (url, stale) = resolved
      let scoped = url.startAccessingSecurityScopedResource()
      if stale, let renewed = try? url.bookmarkData(options: [], includingResourceValuesForKeys: nil, relativeTo: nil) {
        folderBookmark = renewed
      }
      folderName = url.lastPathComponent
      return OpenFolder(url: url, name: url.lastPathComponent, path: url.path, scoped: scoped)
    }
    return access == .save ? documentsFolder : nil
  }

  private var documentsFolder: OpenFolder {
    OpenFolder(url: Self.documents, name: Self.documentsName, path: Self.documents.path, scoped: false)
  }

  /// The context line for the next message (the desktop's).
  var filesContextLine: String {
    switch fileAccess {
    case .off: return ClaudeFiles.contextLine(.off, folderName: "", folderPath: "")
    case .save: return ClaudeFiles.contextLine(.save, folderName: folderName ?? Self.documentsName, folderPath: "")
    case .folder:
      guard let folder = openFolder(for: .folder) else { return ClaudeFiles.contextLine(.off, folderName: "", folderPath: "") }
      folder.close()
      // The folder's name: its path on iOS means nothing to the user.
      return ClaudeFiles.contextLine(.folder, folderName: folder.name, folderPath: "“\(folder.name)”")
    }
  }

  private var storedKey: String? {
    Keychain.data(Self.keyAccount(provider)).flatMap { String(data: $0, encoding: .utf8) }.flatMap { $0.isEmpty ? nil : $0 }
  }

  func setKey(_ key: String) {
    let key = key.trimmingCharacters(in: .whitespacesAndNewlines)
    Keychain.set(key.isEmpty ? nil : Data(key.utf8), Self.keyAccount(provider))
    keyHint = key.isEmpty ? nil : ClaudeEndpoint.keyHint(key)
    revision += 1
  }

  func removeKey() { setKey("") }

  /// The typed endpoint URL is usable (or empty).
  var baseURLIsValid: Bool {
    // An OpenAI-compatible server has no URL of its own: empty isn't valid.
    ClaudeEndpoint.parseBaseURL(baseURLText, provider: provider) != nil
      || (provider == .compatible && baseURLText.trimmingCharacters(in: .whitespaces).isEmpty)
  }

  /// Where requests go, with the key; nil without a key (an
  /// OpenAI-compatible server may take none) or with a bad URL.
  var endpoint: ClaudeEndpoint? {
    if usesChatGPT { return .chatGPT { [chatGPT] in await chatGPT.accessToken() } }
    guard let base = ClaudeEndpoint.parseBaseURL(baseURLText, provider: provider) else { return nil }
    guard let key = storedKey ?? (provider == .compatible ? "" : nil) else { return nil }
    return ClaudeEndpoint(
      provider: provider, baseURL: base, authStyle: authStyle, apiKey: key, allowOAuthToken: acceptTokenRisks)
  }

  func endpointChanged() { revision += 1 }

  /// The picker's models: the listed (or known) ones, plus the saved one if
  /// it isn't among them (a gateway's own id).
  var pickerModels: [ClaudeModel] { pickerModels(including: model) }

  /// The same for another picker's choice (a sidebar feature's model).
  func pickerModels(including chosen: String) -> [ClaudeModel] {
    if chosen.isEmpty { return [ClaudeModel(id: "", displayName: String(localized: "Same as Chat", comment: "Settings → AI: a sidebar feature's model picker, using the chat's model."))] + models }
    return models.contains { $0.id == chosen } ? models : [ClaudeModel(id: chosen, displayName: chosen)] + models
  }

  /// Whether Claude can answer the sidebar's small requests: a key is saved
  /// (and usable; an OpenAI-compatible server may need none) and the
  /// endpoint URL is valid.
  var isSetUp: Bool {
    (hasKey || provider == .compatible) && !model.isEmpty && (endpoint.map { !$0.needsTokenRisksAccepted } ?? false)
  }

  /// A sidebar feature's switch, by its key (`ClaudeQuick`).
  func isOn(_ feature: String) -> Bool {
    switch feature {
    case ClaudeQuick.nameLinkFoldersKey: nameLinkFolders
    case ClaudeQuick.tidyTodayKey: tidyToday
    case ClaudeQuick.shortTabTitlesKey: shortTabTitles
    case ClaudeQuick.commandBarAskKey: commandBarAsk
    default: false
    }
  }

  // MARK: Shared files (common/claude/, bundled)

  static let systemPrompt: String = bundled("system_prompt", "md") ?? ""
  static let pageAgent: String = bundled("page_agent", "js") ?? ""
  /// The prompts of Claude's small requests in the sidebar
  /// (docs/design/ai-sidebar.md), one section per feature.
  static let sidebarPrompts: String = bundled("sidebar_prompts", "md") ?? ""
  /// The tool definitions sent to the API (each entry's `definition`;
  /// its `scope` stays here, ClaudeTools.scopes).
  /// Entries for other platforms (`"platforms": ["desktop"]`) are left
  /// out; an entry without `platforms` is for every platform.
  static let tools: [JSONValue] = toolEntries.filter { !["memory", "devtools", "boosts"].contains($0["scope"]?.string ?? "") }
    .compactMap { $0["definition"] }
  /// The developer tools, sent while "Let AI Use Developer Tools" is
  /// on (and for the rest of a chat that had them).
  static let devtoolsTools: [JSONValue] = toolEntries.filter { $0["scope"]?.string == "devtools" }
    .compactMap { $0["definition"] }
  /// The Boost tools (list_boosts, save_boost, delete_boost), sent while
  /// "Let AI Make Boosts" is on (and for the rest of a chat that had
  /// them).
  static let boostTools: [JSONValue] = toolEntries.filter { $0["scope"]?.string == "boosts" }
    .compactMap { $0["definition"] }
  /// The memory tools (remember, update_memory, forget), sent while Claude
  /// may save memories.
  static let memoryTools: [JSONValue] = toolEntries.filter { $0["scope"]?.string == "memory" }
    .compactMap { $0["definition"] }
  private static let toolEntries: [JSONValue] =
    bundled("tools", "json").flatMap { JSONValue.parse($0)?["tools"]?.array }?.filter(isForIOS) ?? []

  nonisolated static func isForIOS(_ entry: JSONValue) -> Bool {
    guard let platforms = entry["platforms"]?.array else { return true }
    return platforms.contains("ios")
  }

  private static func bundled(_ name: String, _ ext: String) -> String? {
    Bundle.main.url(forResource: name, withExtension: ext).flatMap { try? String(contentsOf: $0, encoding: .utf8) }
  }
}

extension Notification.Name {
  /// ClaudeSettings.devtools changed (TabManager applies it).
  static let claudeDevToolsChanged = Notification.Name("CompassClaudeDevToolsChanged")
}
