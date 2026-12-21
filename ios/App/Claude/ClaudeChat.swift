// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassBoosts
import CompassClaude
import CompassReports
import Foundation
import Observation
import UIKit
import WebKit

/// One window's Claude conversation (the desktop keeps one per window too),
/// in memory, kept when the sheet closes. A message carries the shown
/// page's text when attached; Claude's tool calls run on the tab the chat
/// is about (ClaudeTools), one after the other, and their results go back
/// until Claude ends its turn. The loop is the desktop's (claude_chat/app.ts).
@MainActor
@Observable
final class ClaudeChat {
  /// A tool call's state, as its row in the reply shows it.
  struct ToolView {
    var running = true
    var isError = false
    var text = ""
    var image: UIImage?
    /// What a memory tool changed: shown as a line with Undo.
    var memory: ClaudeTools.MemoryChange?
    var memoryUndone = false
    /// What a Boost tool changed: shown as a line with Undo.
    var boost: ClaudeTools.BoostChange?
    var boostUndone = false
  }

  /// A write waiting for the user (the approval card).
  struct Approval: Identifiable {
    let id = UUID()
    let tool: String
    let title: String
    let detail: String
    /// "Allow for This Chat" is offered (not for a Boost's JavaScript).
    let allowForChat: Bool
    let symbol: String
  }

  enum Decision {
    case allow
    /// That tool, until New Chat.
    case allowForChat
    case deny
  }

  private(set) var conversation = Conversation()
  /// Writes waiting for the user, in order; the card shows the first.
  private(set) var approvals: [Approval] = []
  @ObservationIgnored private var waiting: [UUID: CheckedContinuation<Bool, Never>] = [:]
  /// Tools allowed for this chat ("Allow for This Chat").
  @ObservationIgnored private var allowedForChat: Set<String> = []
  private(set) var streaming = false
  /// Each tool call's state, by tool_use id.
  private(set) var toolViews: [String: ToolView] = [:]
  /// The tab Claude is acting on while it runs tools (its sidebar row is
  /// tinted).
  private(set) var actingTab: String?
  /// The next message carries the shown page's text (on by default; the
  /// same page isn't sent twice in a row).
  var attachPage = true
  /// What's written in the field but not sent: kept when the sheet closes,
  /// and across New Chat.
  var draft = ""
  /// Messages written while Claude replied, oldest first: the next goes
  /// when a reply ends without an error (docs/design/claude.md, "Chat
  /// UI").
  private(set) var queued: [String] = []
  /// For the queue's next message, which goes when a reply ends.
  @ObservationIgnored private weak var queueApp: AppModel?
  @ObservationIgnored private var attachedURL = ""
  @ObservationIgnored private var task: Task<Void, Never>?
  @ObservationIgnored private var tools: ClaudeTools?
  /// The memory this chat started with, and whether it may save more: in
  /// the system prompt, which never changes within a chat.
  @ObservationIgnored private var chatMemory: (block: String, tools: Bool)?
  /// The developer tools were on at some message of this chat: their
  /// definitions stay for the rest of it (a conversation's tools only grow,
  /// as on the desktop); while off they refuse.
  @ObservationIgnored private var chatDevTools = false
  /// The same for the Boost tools.
  @ObservationIgnored private var chatBoosts = false

  /// The page's text, at most this long (the desktop's).
  static let maxPageChars = 50000
  /// Tool rounds per message before Claude is stopped (the desktop's).
  static let maxToolRounds = 40
  /// Claude's own content world for the page script.
  static let world = WKContentWorld.world(name: "claude")

  var isEmpty: Bool { conversation.turns.isEmpty }

  /// The field: sent; queued while Claude replies; or, empty between
  /// replies, the next queued message.
  func submit(app: AppModel) {
    let text = draft.trimmingCharacters(in: .whitespacesAndNewlines)
    if streaming {
      guard !text.isEmpty else { return }
      queued.append(text)
      draft = ""
    } else if text.isEmpty {
      sendQueued(app: app)
    } else if send(text, app: app) {
      draft = ""
    }
  }

  /// A queued message back into the field, before what's there, to change.
  func editQueued(at index: Int) {
    guard queued.indices.contains(index) else { return }
    draft = Self.joined([queued.remove(at: index), draft])
  }

  func removeQueued(at index: Int) {
    guard queued.indices.contains(index) else { return }
    queued.remove(at: index)
  }

  private func sendQueued(app: AppModel) {
    guard !streaming, let next = queued.first, send(next, app: app) else { return }
    queued.removeFirst()
  }

  /// Paragraphs, without the empty ones.
  private static func joined(_ texts: [String]) -> String {
    texts.map { $0.trimmingCharacters(in: .whitespacesAndNewlines) }.filter { !$0.isEmpty }.joined(separator: "\n\n")
  }

  /// False when it isn't sent (nothing to send, a reply going, Incognito).
  @discardableResult
  func send(_ text: String, app: AppModel) -> Bool {
    let text = text.trimmingCharacters(in: .whitespacesAndNewlines)
    guard !text.isEmpty, !streaming, app.shownTab.map({ app.tabs.isIncognito($0.id) }) != true else { return false }
    queueApp = app
    streaming = true
    // One message the user sent (tool rounds aren't counted).
    Analytics.shared.count(.aiMessages)
    conversation.closeOpenTools("Not run: the reply ended first.")
    let tools = self.tools ?? ClaudeTools(app: app)
    self.tools = tools
    tools.approve = { [weak self] approval in await self?.ask(approval) ?? false }
    // Claude's tools act on this tab until the next message.
    tools.targetTab = app.shownTab?.id
    tools.taskTab = app.shownTab?.id
    let view = app.shownTab.flatMap { app.tabs.live[$0.id] }
    let wantsPage = attachPage && view?.url?.absoluteString != attachedURL
    let windowTabs = Self.windowTabs(app)
    task = Task { [weak self] in
      var page: (url: String, title: String, text: String, truncated: Bool)?
      if wantsPage, let view { page = await Self.pageText(view) }
      guard let self, !Task.isCancelled else { return }
      if let page { self.attachedURL = page.url }
      self.conversation.addUser(text: text, page: page)
      await self.run(windowTabs: windowTabs)
    }
    return true
  }

  /// The last message again, after a failed reply.
  func retry(app: AppModel) {
    guard !streaming, let last = conversation.turns.last, last.role == .assistant, last.error != nil else { return }
    queueApp = app
    streaming = true
    // The failed reply goes: with it, messages() leaves out the message it
    // answered (as for a new message), and Retry sent none.
    conversation.removeFailedReply()
    let windowTabs = Self.windowTabs(app)
    task = Task { [weak self] in await self?.run(windowTabs: windowTabs) }
  }

  func stop() {
    denyAll()
    task?.cancel()
    task = nil
    conversation.finishReply()
    closeOpenTools("Stopped by the user.")
    streaming = false
    actingTab = nil
    ClaudeTools.releaseRendering()
    tools?.endEmulation()
    // What was queued goes back into the field, before what's there.
    if !queued.isEmpty {
      draft = Self.joined(queued + [draft])
      queued = []
    }
  }

  func newChat() {
    queued = []
    stop()
    conversation.clear()
    toolViews = [:]
    tools?.forget()
    attachedURL = ""
    attachPage = true
    chatMemory = nil
    chatDevTools = false
    chatBoosts = false
    allowedForChat = []
  }

  /// "Continue in Chat" from the command bar's answer
  /// (docs/design/ai-sidebar.md, "Ask in the command bar"): a new chat
  /// that starts with the question and its answer.
  func seed(question: String, answer: String) {
    newChat()
    conversation.addUser(text: question)
    conversation.addAssistant(text: answer)
  }

  /// Asks the user before a file is written; true to go ahead.
  func ask(_ request: ClaudeTools.Approval) async -> Bool {
    if request.allowForChat && allowedForChat.contains(request.tool) { return true }
    guard streaming else { return false }
    let approval = Approval(
      tool: request.tool, title: request.title, detail: request.detail, allowForChat: request.allowForChat,
      symbol: request.symbol)
    return await withCheckedContinuation { continuation in
      waiting[approval.id] = continuation
      approvals.append(approval)
    }
  }

  /// The card's answer.
  func answer(_ id: UUID, _ decision: Decision) {
    guard let continuation = waiting.removeValue(forKey: id) else { return }
    if decision == .allowForChat, let approval = approvals.first(where: { $0.id == id }), approval.allowForChat {
      allowedForChat.insert(approval.tool)
    }
    approvals.removeAll { $0.id == id }
    continuation.resume(returning: decision != .deny)
  }

  /// Stop and New Chat: whatever waits is denied.
  private func denyAll() {
    let pending = waiting
    waiting = [:]
    approvals = []
    for continuation in pending.values { continuation.resume(returning: false) }
  }

  /// A memory line's Undo: the memory goes back to what it was.
  func undoMemory(_ toolID: String) {
    guard var view = toolViews[toolID], let change = view.memory, !view.memoryUndone else { return }
    let memory = ClaudeMemoryStore.shared
    let undone = change.before.map { memory.restore($0) } ?? (memory.remove(change.id) != nil)
    if undone {
      view.memoryUndone = true
      toolViews[toolID] = view
    }
  }

  /// A Boost line's Undo: the Boost goes back to what it was (or away, if
  /// Claude made it).
  func undoBoost(_ toolID: String) {
    guard var view = toolViews[toolID], let change = view.boost, !view.boostUndone else { return }
    let store = BoostStore.shared
    let undone = change.before.map { store.restore($0) } ?? (store.remove(change.boost.id) != nil)
    if undone {
      view.boostUndone = true
      toolViews[toolID] = view
    }
  }

  /// The chat's memory, taken when its first message goes.
  private func frozenMemory() -> (block: String, tools: Bool) {
    if let chatMemory { return chatMemory }
    let settings = ClaudeSettings.shared
    let memory: (block: String, tools: Bool) =
      settings.memoryEnabled ? (ClaudeMemoryStore.shared.promptBlock, settings.memorySave) : ("", false)
    chatMemory = memory
    return memory
  }

  /// Replies, and tool rounds while Claude asks for tools.
  private func run(windowTabs: String) async {
    var rounds = 0
    while streaming, !Task.isCancelled {
      await reply(windowTabs: windowTabs)
      guard streaming, !Task.isCancelled, let turn = conversation.turns.last, turn.role == .assistant,
        turn.error == nil, turn.stopReason == "tool_use"
      else { break }
      rounds += 1
      if rounds > Self.maxToolRounds {
        closeOpenTools("Not run: Claude used many steps; the user may ask to go on.")
        conversation.failLastReply(
          String(
            localized: "The AI stopped after \(Self.maxToolRounds) steps.",
            comment: "Claude chat: error under a reply that used too many tool steps; the argument is the limit."))
        break
      }
      await runTools(turn)
    }
    if !Task.isCancelled { streaming = false }
    actingTab = nil
    ClaudeTools.releaseRendering()
    // The queue goes on, unless the reply failed: then it waits for the
    // user (Retry, or Send).
    if !Task.isCancelled, conversation.turns.last?.error == nil, let app = queueApp {
      sendQueued(app: app)
    }
  }

  private func reply(windowTabs: String) async {
    let settings = ClaudeSettings.shared
    guard let endpoint = settings.endpoint else {
      conversation.startReply()
      conversation.finishReply(
        error: String(localized: "Add an API key in Settings → AI.", comment: "Claude chat: error when no API key is set."))
      return
    }
    if endpoint.needsTokenRisksAccepted {
      conversation.startReply()
      conversation.finishReply(error: ClaudeEndpoint.tokenRisksMessage)
      return
    }
    let started = settings.revision
    let memory = frozenMemory()
    if settings.devtools { chatDevTools = true }
    if settings.boosts { chatBoosts = true }
    var options = ChatRequest.Options(
      model: settings.model, systemPrompt: ClaudeSettings.systemPrompt,
      tools: ClaudeSettings.tools + (memory.tools ? ClaudeSettings.memoryTools : [])
        + (chatDevTools ? ClaudeSettings.devtoolsTools : []) + (chatBoosts ? ClaudeSettings.boostTools : []),
      browserScope: settings.browserScope, windowTabs: windowTabs, claudeAPI: endpoint.isClaudeAPI,
      oauthToken: endpoint.usesOAuthToken, memory: memory.block, files: settings.filesContextLine,
      devtools: settings.devtools)
    let cacheMemory = CacheLevelMemory()
    options.cacheLevel = cacheMemory.level(for: endpoint.baseURL, isClaudeAPI: endpoint.isClaudeAPI)
    options.locale = Locale.preferredLanguages.first ?? "en-US"
    // The messages once, before the reply starts: every attempt sends them.
    let messages = conversation.messages()
    conversation.startReply()
    // A gateway that adds cache breakpoints of its own refuses ours past the
    // API's 4: step down (only the top-level one, then none) while it
    // refuses and nothing showed yet (thinking doesn't count), and remember
    // for this endpoint the level that got through. Only the last attempt's
    // error shows.
    let outcome = await ChatRequest.send(
      messages: messages, options: options,
      canStepDown: { [weak self] in
        guard let self else { return false }
        return self.streaming && !Task.isCancelled && !self.conversation.streamingTurnHasOutput
      },
      restart: { [weak self] in self?.conversation.restartReply() },
      send: { [weak self] request in
        guard let self else { return nil }
        return await self.stream(request, endpoint, started)
      })
    let error = outcome.error
    if outcome.steppedDown, error == nil {
      cacheMemory.remember(outcome.level, for: endpoint.baseURL, isClaudeAPI: endpoint.isClaudeAPI)
    }
    guard streaming, !Task.isCancelled else { return }  // stopped
    conversation.finishReply(error: settings.revision == started ? error
        : String(
          localized: "The key or endpoint changed.",
          comment: "Claude chat: error when the API key or endpoint changed during a reply."))
  }

  private func stream(_ request: ChatRequest, _ endpoint: ClaudeEndpoint, _ started: Int) async -> String? {
    let settings = ClaudeSettings.shared
    return await ClaudeClient.stream(request, endpoint: endpoint) { [weak self] name, data in
      guard let self, self.streaming, settings.revision == started else { return }
      self.conversation.apply(event: name, data: data)
    }
  }

  /// Runs the reply's tool calls one after the other, then adds their
  /// results.
  private func runTools(_ turn: Conversation.Turn) async {
    guard let tools else { return }
    let calls = turn.content.filter { $0["type"]?.string == "tool_use" }
    var results: [JSONValue] = []
    for call in calls {
      guard let id = call["id"]?.string else { continue }
      if Task.isCancelled || !streaming {
        results.append(Self.result(id, .error("Stopped by the user.")))
        continue
      }
      toolViews[id] = ToolView()
      actingTab = tools.targetTab
      let result = await tools.run(call["name"]?.string ?? "", input: call["input"] ?? .object([:]))
      var view = ToolView(
        running: false, isError: result.isError, memory: result.memoryChange, boost: result.boostChange)
      for block in result.content {
        if let text = block["text"]?.string { view.text += text }
        if let data = block["source"]?["data"]?.string, let bytes = Data(base64Encoded: data) {
          view.image = UIImage(data: bytes)
        }
      }
      toolViews[id] = view
      results.append(Self.result(id, result))
    }
    conversation.addToolResults(results)
    actingTab = tools.targetTab
  }

  private static func result(_ id: String, _ result: ClaudeTools.Result) -> JSONValue {
    var block: [String: JSONValue] = ["type": "tool_result", "tool_use_id": .string(id), "content": .array(result.content)]
    if result.isError { block["is_error"] = true }
    return .object(block)
  }

  private func closeOpenTools(_ why: String) {
    if let last = conversation.turns.last, last.role == .assistant {
      for block in last.content where block["type"]?.string == "tool_use" {
        if let id = block["id"]?.string, toolViews[id]?.running ?? true {
          toolViews[id] = ToolView(running: false, isError: true, text: why)
        }
      }
    }
    conversation.closeOpenTools(why)
  }

  /// The shown space's open tabs, titles and URLs, as the desktop sends its
  /// window's (data, not instructions; the prompt says so).
  private static func windowTabs(_ app: AppModel) -> String {
    guard let space = app.selectedSpace else { return "" }
    let tabs = (space.pinned.children.flatMap(\.subtree) + space.today.children.flatMap(\.subtree))
      .filter { $0.isTab && $0.isPhoneVisible }
      .prefix(40)
    return tabs.map { "- \($0.displayTitle) — \($0.url)" }.joined(separator: "\n")
  }

  /// The page's main text, through the shared page script.
  private static func pageText(_ view: WKWebView) async -> (url: String, title: String, text: String, truncated: Bool)? {
    guard let url = view.url, ["http", "https"].contains(url.scheme?.lowercased() ?? "") else { return nil }
    let body = ClaudeSettings.pageAgent + "\n;return globalThis.__compassAgent.pageText(opts);"
    guard let result = try? await view.callAsyncJavaScript(
      body, arguments: ["opts": ["max_chars": maxPageChars]], in: nil, contentWorld: world) as? [String: Any],
      result["ok"] as? Bool == true
    else { return nil }
    return (
      result["url"] as? String ?? url.absoluteString, result["title"] as? String ?? view.title ?? "",
      result["text"] as? String ?? "", result["truncated"] as? Bool ?? false
    )
  }
}
