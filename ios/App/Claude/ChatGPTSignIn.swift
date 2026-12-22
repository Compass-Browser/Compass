// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassClaude
import SafariServices
import SwiftUI
import UIKit

/// "Continue with ChatGPT" (docs/design/ai-providers.md, "Sign in with
/// ChatGPT"): ChatGPT's page opens over the app, which has to keep running
/// to hear the answer on its loopback port, and closes once it's done.
struct ChatGPTSignInButton: View {
  private struct Page: Identifiable {
    let id = UUID()
    let url: URL
  }

  @State private var page: Page?
  @State private var error: String?
  @State private var stayAwake = BackgroundTime()

  private var settings: ClaudeSettings { .shared }

  var body: some View {
    Button {
      signIn()
    } label: {
      HStack {
        Text("Continue with ChatGPT")
        if settings.chatGPT.isSigningIn { ProgressView() }
      }
    }
    .accessibilityIdentifier("ChatGPTSignIn")
    .fullScreenCover(item: $page, onDismiss: { settings.chatGPT.cancelSignIn() }) { page in
      SafariPage(url: page.url) { self.page = nil }
        .ignoresSafeArea()
        // Away for a code in the mail, say: Compass stays reachable as long
        // as the system lets it, and listens again once back.
        .onReceive(NotificationCenter.default.publisher(for: UIApplication.didEnterBackgroundNotification)) { _ in
          stayAwake.begin()
        }
        .onReceive(NotificationCenter.default.publisher(for: UIApplication.didBecomeActiveNotification)) { _ in
          if !stayAwake.end() { Task { await settings.chatGPT.resumeSignIn() } }
        }
    }
    if let message = error ?? settings.chatGPT.endedReason {
      Text(message).font(.callout).foregroundStyle(.red)
    }
  }

  private func signIn() {
    error = nil
    Task {
      let result = await settings.signInWithChatGPT { page = Page(url: $0) }
      page = nil
      error = result.flatMap { $0.isEmpty ? nil : $0 }
    }
  }
}

/// Time to run in the background, while the system gives it (about half a
/// minute).
@MainActor
private final class BackgroundTime {
  private var task = UIBackgroundTaskIdentifier.invalid

  func begin() {
    _ = end()
    task = UIApplication.shared.beginBackgroundTask(withName: "ChatGPT sign-in") { [weak self] in
      MainActor.assumeIsolated { _ = self?.end() }
    }
  }

  /// Whether it was still running: the app was never suspended.
  func end() -> Bool {
    guard task != .invalid else { return false }
    UIApplication.shared.endBackgroundTask(task)
    task = .invalid
    return true
  }
}

/// The system's web page in the app; `done` when the user closes it.
private struct SafariPage: UIViewControllerRepresentable {
  let url: URL
  let done: () -> Void

  func makeCoordinator() -> Coordinator { Coordinator(done: done) }

  func makeUIViewController(context: Context) -> SFSafariViewController {
    let controller = SFSafariViewController(url: url)
    controller.dismissButtonStyle = .cancel
    controller.delegate = context.coordinator
    return controller
  }

  func updateUIViewController(_ controller: SFSafariViewController, context: Context) {}

  final class Coordinator: NSObject, SFSafariViewControllerDelegate {
    let done: () -> Void
    init(done: @escaping () -> Void) { self.done = done }
    func safariViewControllerDidFinish(_ controller: SFSafariViewController) { done() }
  }
}
