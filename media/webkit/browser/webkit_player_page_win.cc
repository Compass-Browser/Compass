// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// WebKitPlayerPage on Windows: a page of the Widevine helper
// (docs/design/widevine-helper.md), with the same messages as the WKWebView
// page on macOS.

#include <map>
#include <set>
#include <utility>
#include <vector>

#include "base/logging.h"
#include "base/no_destructor.h"
#include "compass/media/webkit/browser/webkit_player_page.h"
#include "compass/media/webkit/browser/widevine_helper_win.h"

namespace compass::webkit {

namespace {

std::set<WebKitPlayerPage*>& LivePages() {
  static base::NoDestructor<std::set<WebKitPlayerPage*>> pages;
  return *pages;
}

}  // namespace

struct WebKitPlayerPage::Platform : public WidevineHelper::Page {
  explicit Platform(WebKitPlayerPage* page) : page(page) {}

  // WidevineHelper::Page:
  void OnHelperMessage(base::DictValue message) override {
    if (const std::string* op = message.FindString("op")) {
      page->OnMessage(std::string(*op), message);
    }
  }
  void OnHelperGone() override { page->OnGone(); }

  const raw_ptr<WebKitPlayerPage> page;
  int id = 0;
  // Appended bytes, until their message is relayed.
  std::map<int, std::vector<uint8_t>> chunks;
  int next_chunk = 0;
};

// static
scoped_refptr<WebKitPlayerPage> WebKitPlayerPage::Create(
    const std::optional<std::string>& data_store_id) {
  scoped_refptr<WebKitPlayerPage> page(new WebKitPlayerPage());
  if (!page->Init(data_store_id)) {
    return nullptr;
  }
  return page;
}

// static
int WebKitPlayerPage::live_count_for_testing() {
  return static_cast<int>(LivePages().size());
}

// static
void WebKitPlayerPage::KillAllForTesting() {
  for (WebKitPlayerPage* page : std::set<WebKitPlayerPage*>(LivePages())) {
    WidevineHelper::Get().ClosePage(page->platform_->id);
    page->OnGone();
  }
}

WebKitPlayerPage::WebKitPlayerPage()
    : platform_(std::make_unique<Platform>(this)) {
  LivePages().insert(this);
}

WebKitPlayerPage::~WebKitPlayerPage() {
  LivePages().erase(this);
  WidevineHelper::Get().ClosePage(platform_->id);
}

bool WebKitPlayerPage::Init(const std::optional<std::string>& data_store_id) {
  if (!WidevineHelper::IsInstalled()) {
    return false;
  }
  // The helper keeps nothing, so there's no store to choose. It holds
  // messages back until its page has loaded.
  platform_->id = WidevineHelper::Get().OpenPage(platform_.get());
  loaded_ = true;
  return true;
}

uint32_t WebKitPlayerPage::ca_context_id() const {
  return 0;  // No picture.
}

int WebKitPlayerPage::AddChunk(base::span<const uint8_t> data) {
  const int chunk = platform_->next_chunk++;
  platform_->chunks[chunk] = std::vector<uint8_t>(data.begin(), data.end());
  return chunk;
}

void WebKitPlayerPage::OnLoaded() {}

void WebKitPlayerPage::OnGone() {
  gone_ = true;
  platform_->chunks.clear();
  // The clients may drop the page.
  scoped_refptr<WebKitPlayerPage> keep(this);
  if (player_) {
    player_->OnPageGone();
  }
  auto cdms = cdms_;
  for (auto& [id, cdm] : cdms) {
    cdm->OnPageGone();
  }
}

void WebKitPlayerPage::OnMessage(const std::string& op,
                                 const base::DictValue& message) {
  // Not the messages themselves: they hold licence requests.
  VLOG(op == "state" ? 2 : 1) << "Widevine helper page: " << op;
  if (op == "error") {
    const std::string* text = message.FindString("message");
    LOG(ERROR) << "Widevine helper page: " << (text ? *text : "error");
  }
  Client* client = player_.get();
  if (op.starts_with("cdm.")) {
    const std::string* cdm = message.FindString("cdm");
    auto it = cdm ? cdms_.find(*cdm) : cdms_.end();
    client = it == cdms_.end() ? nullptr : it->second.get();
  }
  if (client) {
    client->OnPageMessage(op, message);
  }
}

void WebKitPlayerPage::Relay(base::DictValue message) {
  std::vector<uint8_t> data;
  if (std::optional<int> chunk = message.FindInt("chunk")) {
    auto it = platform_->chunks.find(*chunk);
    if (it != platform_->chunks.end()) {
      data = std::move(it->second);
      platform_->chunks.erase(it);
    }
  }
  if (gone_) {
    return;
  }
  const std::string* op = message.FindString("op");
  VLOG(op && *op == "append" ? 2 : 1)
      << "Widevine helper relay: " << (op ? *op : "");
  WidevineHelper::Get().Send(platform_->id, std::move(message),
                             std::move(data));
}

}  // namespace compass::webkit
