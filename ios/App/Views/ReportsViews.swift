// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

import CompassReports
import PhotosUI
import SwiftUI
import UIKit
import WebKit

// Optional, anonymous analytics, feedback and crash reports (ReportsController):
// Settings › Privacy, Send Feedback, and the crash prompt. Each shows
// exactly what it sends ("See What's Sent").

/// JSON as it's sent, monospaced and selectable; very long text (a crash
/// diagnostic) is cut for the screen, never for the server.
struct SentJSON: View {
  let json: String
  static let shownLimit = 20_000

  var body: some View {
    VStack(alignment: .leading, spacing: 6) {
      Text(verbatim: String(json.prefix(Self.shownLimit)))
        .font(.caption.monospaced())
        .textSelection(.enabled)
        .frame(maxWidth: .infinity, alignment: .leading)
        .fixedSize(horizontal: false, vertical: true)
      if json.count > Self.shownLimit {
        Text("…and \(json.count - Self.shownLimit) more characters.")
          .font(.caption)
          .foregroundStyle(.secondary)
      }
    }
  }
}

/// What analytics sends and doesn't, in a few words (the onboarding's step
/// and Settings).
struct AnalyticsSummary: View {
  var body: some View {
    VStack(alignment: .leading, spacing: 6) {
      Label("Which features you use and how often, and how many times Compass quit unexpectedly. Once a day at most.", inlineIcon: "icon.check-circle")
      Label("Never what you browse: no URLs, no searches, no identifiers of you or this device.", inlineIcon: "icon.block-ads")
    }
    .font(.subheadline)
    .foregroundStyle(.secondary)
  }
}

// MARK: Settings › Privacy

/// Settings' Privacy section: the analytics switch and what it sends.
struct PrivacySettingsSection: View {
  @Environment(AppModel.self) private var app

  var body: some View {
    let reports = app.services.reports
    Section {
      Toggle(isOn: Binding(get: { reports.analyticsEnabled }, set: { reports.setAnalyticsEnabled($0) })) {
        VStack(alignment: .leading, spacing: 2) {
          SettingsLabel("Share Anonymous Usage", "icon.shield-check", .blue)
          Text("A daily count of the features you use. No browsing, no URLs, no identifiers.")
            .font(.caption).foregroundStyle(.secondary).padding(.leading, 44)
        }
      }
      .accessibilityIdentifier("SettingsAnalytics")
      NavigationLink { AnalyticsDataView() } label: {
        SettingsLabel("See What's Sent", "icon.view", .gray)
      }
      .accessibilityIdentifier("SettingsAnalyticsData")
    } header: {
      Text("Privacy")
    } footer: {
      Text("Crash reports are never sent on their own: after a crash, Compass asks first.")
    }
  }
}

/// The last ping sent and the next one, as JSON.
struct AnalyticsDataView: View {
  @Environment(AppModel.self) private var app

  var body: some View {
    let reports = app.services.reports
    Form {
      Section {
        SentJSON(json: reports.nextPing)
      } header: {
        Text("Next Report")
      } footer: {
        if reports.analyticsEnabled {
          Text("Sent at most once a day while this is on. The counts start over after each report.")
        } else {
          Text("Share Anonymous Usage is off, so nothing is sent.")
        }
      }
      Section("Last Report Sent") {
        if let last = reports.lastPing {
          SentJSON(json: last)
        } else {
          Text("None sent yet.").foregroundStyle(.secondary)
        }
      }
    }
    .navigationTitle("What's Sent")
    .navigationBarTitleDisplayMode(.inline)
  }
}

// MARK: Feedback

/// Send Feedback, from Settings and the page menu: a bug or an idea, with
/// a screenshot of the page and the device's details only if the user adds
/// them (both off at first).
struct FeedbackView: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  /// The page a screenshot can show (from the page menu); nil from Settings.
  let page: WKWebView?

  private enum Phase: Equatable { case editing, sending, sent, failed }

  @State private var kind = FeedbackReport.Kind.bug
  @State private var text = ""
  @State private var contact = ""
  @State private var addScreenshot = false
  /// System info starts ticked; the picture doesn't.
  @State private var addSystem = true
  @State private var screenshot: FeedbackScreenshot?
  /// The user's own, and those just picked, being read.
  @State private var images: [FeedbackImage] = []
  @State private var picked: [PhotosPickerItem] = []
  @State private var imageFailed = false
  @State private var appeared = false
  @State private var phase = Phase.editing
  @FocusState private var textFocused: Bool

  private var reports: ReportsController { app.services.reports }

  private var placeholder: LocalizedStringKey {
    if kind == .bug { return "What went wrong?" }
    return "What would make Compass better?"
  }

  private var report: FeedbackReport {
    reports.feedback(kind: kind, text: text, contact: contact, system: addSystem)
  }

  var body: some View {
    NavigationStack {
      Form {
        Section {
          Picker("Kind", selection: $kind) {
            Text("Bug").tag(FeedbackReport.Kind.bug)
            Text("Idea").tag(FeedbackReport.Kind.idea)
          }
          .pickerStyle(.segmented)
          .listRowBackground(Color.clear)
          .listRowInsets(EdgeInsets())
        }
        Section {
          TextField(placeholder, text: $text, axis: .vertical)
            .lineLimit(5...12)
            .focused($textFocused)
            .onChange(of: text) { _, new in
              if new.count > FeedbackReport.maxText { text = String(new.prefix(FeedbackReport.maxText)) }
            }
            .accessibilityIdentifier("FeedbackText")
        } footer: {
          Text("\(text.count) of \(FeedbackReport.maxText) characters")
        }
        Section {
          TextField("Email or other contact", text: $contact)
            .textContentType(.emailAddress)
            .keyboardType(.emailAddress)
            .textInputAutocapitalization(.never)
            .autocorrectionDisabled()
        } footer: {
          Text("Optional: only if you want an answer.")
        }
        Section {
          if page != nil {
            Toggle("Add a screenshot of this page", isOn: $addScreenshot)
              .accessibilityIdentifier("FeedbackScreenshot")
            if addScreenshot {
              if let screenshot {
                Image(uiImage: screenshot.image)
                  .resizable()
                  .scaledToFit()
                  .frame(maxHeight: 260)
                  .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
                  .frame(maxWidth: .infinity)
                  .accessibilityLabel("Screenshot of the page")
              } else {
                ProgressView().frame(maxWidth: .infinity)
              }
            }
          }
          imageRows
          Toggle(isOn: $addSystem) {
            VStack(alignment: .leading, spacing: 2) {
              Text("Add system info")
              Text("Your device's model, memory and processor type.")
                .font(.caption).foregroundStyle(.secondary)
            }
          }
          .accessibilityIdentifier("FeedbackSystem")
        }
        Section {
          DisclosureGroup("See What's Sent") {
            SentJSON(json: Reports.text(report))
            if addScreenshot, let screenshot {
              Text("And the screenshot, \(screenshot.description).")
                .font(.caption).foregroundStyle(.secondary)
            }
            if !images.isEmpty {
              Text("And the images you added, as a JPEG, without the place or time they were taken.")
                .font(.caption).foregroundStyle(.secondary)
            }
          }
        } footer: {
          Text("The Compass team reads every report, and may post bugs and ideas as public GitHub issues.")
        }
      }
      .navigationTitle("Send Feedback")
      .navigationBarTitleDisplayMode(.inline)
      .toolbar {
        ToolbarItem(placement: .cancellationAction) {
          Button("Cancel") { dismiss() }
        }
        ToolbarItem(placement: .confirmationAction) {
          if phase == .sending {
            ProgressView()
          } else {
            Button("Send") { send() }
              .fontWeight(.semibold)
              .disabled(!report.isValid || (addScreenshot && screenshot == nil) || !picked.isEmpty)
              .accessibilityIdentifier("FeedbackSend")
          }
        }
      }
      .disabled(phase == .sending)
      .overlay { if phase == .sent { sentView } }
      .alert("Couldn't Send Feedback", isPresented: Binding(get: { phase == .failed }, set: { if !$0 { phase = .editing } })) {
        Button("OK", role: .cancel) {}
      } message: {
        Text("Check your connection and try again.")
      }
      .onChange(of: addScreenshot) { _, on in
        if on, screenshot == nil { Task { await takeScreenshot() } }
      }
      .onChange(of: picked) { _, items in
        textFocused = false
        if !items.isEmpty { Task { await read(items) } }
      }
      .onAppear {
        // Not again as the photo picker closes: the keyboard would cover
        // the images.
        if !appeared { textFocused = true }
        appeared = true
      }
    }
  }

  /// "Add Images…", and the ones added, each with its button to take it out.
  @ViewBuilder private var imageRows: some View {
    if !images.isEmpty {
      ScrollView(.horizontal) {
        HStack(spacing: 10) {
          ForEach(images) { image in
            Image(uiImage: image.preview)
              .resizable()
              .scaledToFill()
              .frame(width: 84, height: 84)
              .clipShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
              .accessibilityLabel("Added image")
              .overlay(alignment: .topTrailing) {
                Button {
                  images.removeAll { $0.id == image.id }
                } label: {
                  Icon("icon.close")
                    .font(.caption2.bold())
                    .foregroundStyle(.white)
                    .frame(width: 24, height: 24)
                    .background(.black.opacity(0.6), in: Circle())
                    .padding(4)
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Remove image")
              }
          }
        }
      }
      .scrollIndicators(.hidden)
    }
    if images.count < ReportPictures.maxImages {
      let reading = !picked.isEmpty
      PhotosPicker(
        selection: $picked, maxSelectionCount: ReportPictures.maxImages - images.count, matching: .images
      ) {
        HStack {
          Text("Add Images…")
          if reading { ProgressView() }
        }
      }
      .disabled(reading)
      .accessibilityIdentifier("FeedbackAddImages")
    }
    if imageFailed {
      Text("Couldn't read that image. Try a PNG or a JPEG.").font(.caption).foregroundStyle(.red)
    }
  }

  private func read(_ items: [PhotosPickerItem]) async {
    imageFailed = false
    for item in items {
      let file = try? await item.loadTransferable(type: Data.self)
      let image = await Task.detached { file.flatMap(FeedbackImage.init) }.value
      if let image, images.count < ReportPictures.maxImages {
        images.append(image)
      } else {
        imageFailed = true
      }
    }
    picked = []
  }

  private var sentView: some View {
    ContentUnavailableView {
      Label("Thank You", unavailableIcon: "icon.check-circle")
    } description: {
      Text("Your feedback was sent.")
    } actions: {
      Button("Done") { dismiss() }.buttonStyle(.borderedProminent)
    }
    .background(Color(.systemGroupedBackground))
  }

  private func send() {
    let report = report
    guard report.isValid else { return }
    let shot = addScreenshot ? screenshot.map { (data: $0.data, mimeType: $0.mimeType) } : nil
    let own = images.map(\.data)
    phase = .sending
    Task {
      var picture = shot
      if !own.isEmpty {
        // One a report: the page's first, then the user's under it.
        let all = (shot.map { [$0.data] } ?? []) + own
        guard let joined = await Task.detached(operation: { ReportPictures.join(all) }).value else {
          phase = .failed
          return
        }
        picture = (data: joined, mimeType: "image/jpeg")
      }
      phase = await reports.send(report, screenshot: picture) ? .sent : .failed
    }
  }

  private func takeScreenshot() async {
    guard let page, let image = try? await page.takeSnapshot(configuration: nil) else {
      addScreenshot = false
      return
    }
    screenshot = await Task.detached { FeedbackScreenshot(image) }.value
    if screenshot == nil { addScreenshot = false }
  }
}

/// An image the user added: a small JPEG, without the file's metadata.
struct FeedbackImage: Identifiable, @unchecked Sendable {
  let id = UUID()
  let preview: UIImage
  let data: Data

  init?(file: Data) {
    guard let data = ReportPictures.read(file), let preview = UIImage(data: data) else { return nil }
    self.data = data
    self.preview = preview
  }
}

/// A screenshot made small enough for the server (4 MB): a JPEG, scaled
/// down until it fits.
struct FeedbackScreenshot: @unchecked Sendable {
  let image: UIImage
  let data: Data
  let mimeType = "image/jpeg"

  init?(_ image: UIImage) {
    var scale: CGFloat = 1
    var data: Data?
    for _ in 0..<6 {
      let size = CGSize(width: image.size.width * scale, height: image.size.height * scale)
      let format = UIGraphicsImageRendererFormat()
      format.scale = image.scale
      let scaled = scale == 1 ? image : UIGraphicsImageRenderer(size: size, format: format).image { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
      if let jpeg = scaled.jpegData(compressionQuality: 0.8), jpeg.count <= ReportsServer.maxScreenshot {
        data = jpeg
        break
      }
      scale *= 0.7
    }
    guard let data else { return nil }
    self.image = image
    self.data = data
  }

  /// "JPEG, 312 KB".
  var description: String {
    "JPEG, " + ByteCountFormatter.string(fromByteCount: Int64(data.count), countStyle: .file)
  }
}

// MARK: Crash prompt

/// "Compass quit unexpectedly": whether to send the report about one crash
/// MetricKit told about. Nothing goes without Send; closing the prompt any
/// way answers it, and the diagnostic is deleted, sent or not.
struct CrashPromptView: View {
  @Environment(AppModel.self) private var app
  @Environment(\.dismiss) private var dismiss
  let crash: CrashStore.Pending

  private enum Phase: Equatable { case asking, sending, sent, failed }
  @State private var note = ""
  @State private var phase = Phase.asking

  private var reports: ReportsController { app.services.reports }

  var body: some View {
    NavigationStack {
      Form {
        Section {
          VStack(alignment: .leading, spacing: 10) {
            Icon("icon.warning")
              .font(.system(size: 26, weight: .semibold))
              .foregroundStyle(.orange)
              .accessibilityHidden(true)
            Text("Compass quit unexpectedly")
              .font(.title3.weight(.bold))
              .accessibilityAddTraits(.isHeader)
            Text("Send a crash report? It helps fix what went wrong.")
              .foregroundStyle(.secondary)
          }
          .padding(.vertical, 4)
        }
        Section {
          TextField("What were you doing?", text: $note, axis: .vertical)
            .lineLimit(2...6)
            .onChange(of: note) { _, new in
              if new.count > CrashReport.maxNote { note = String(new.prefix(CrashReport.maxNote)) }
            }
            .accessibilityIdentifier("CrashNote")
        } footer: {
          Text("Optional.")
        }
        Section {
          DisclosureGroup("See What's Sent") {
            SentJSON(json: Reports.text(reports.crashReport(note: note)))
            Text("And the crash diagnostic iOS recorded:")
              .font(.caption).foregroundStyle(.secondary)
            SentJSON(json: Self.pretty(crash.dump))
          }
        } footer: {
          Text("A crash report can include parts of what Compass had in memory when it quit, such as bits of a page.")
        }
        if phase == .failed {
          Section {
            Label("Couldn't send the report. Try again, or don't send it.", inlineIcon: "icon.cloud-error")
              .foregroundStyle(.red)
          }
        }
        Section {
          Button {
            send()
          } label: {
            HStack {
              Spacer()
              if phase == .sending {
                ProgressView()
              } else {
                Text("Send").fontWeight(.semibold)
              }
              Spacer()
            }
          }
          .disabled(phase == .sending)
          .accessibilityIdentifier("CrashSend")
          Button("Don't Send", role: .cancel) { dismiss() }
            .frame(maxWidth: .infinity)
            .disabled(phase == .sending)
            .accessibilityIdentifier("CrashDontSend")
        }
      }
      .navigationBarTitleDisplayMode(.inline)
      .overlay { if phase == .sent { sentView } }
    }
    .interactiveDismissDisabled(phase == .sending)
    // However it closes, it's answered: never asked again.
    .onDisappear { reports.answered(crash) }
  }

  private var sentView: some View {
    ContentUnavailableView {
      Label("Thank You", unavailableIcon: "icon.check-circle")
    } description: {
      Text("The crash report was sent.")
    } actions: {
      Button("Done") { dismiss() }.buttonStyle(.borderedProminent)
    }
    .background(Color(.systemGroupedBackground))
  }

  private func send() {
    phase = .sending
    Task { phase = await reports.sendCrash(crash, note: note) ? .sent : .failed }
  }

  /// MetricKit's JSON, indented for reading (sent as delivered).
  static func pretty(_ data: Data) -> String {
    guard let object = try? JSONSerialization.jsonObject(with: data),
      let pretty = try? JSONSerialization.data(withJSONObject: object, options: [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes])
    else { return String(decoding: data, as: UTF8.self) }
    return String(decoding: pretty, as: UTF8.self)
  }
}
