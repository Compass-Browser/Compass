// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPASS_BROWSER_WHATS_NEW_WHATS_NEW_H_
#define COMPASS_BROWSER_WHATS_NEW_WHATS_NEW_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/observer_list.h"
#include "base/observer_list_types.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "compass/browser/whats_new/whats_new_notes.h"

namespace network {
class SharedURLLoaderFactory;
class SimpleURLLoader;
}  // namespace network

namespace compass::whats_new {

// After an update, what's new since the version the user last saw
// (docs/design/whats-new.md): the sidebar's "Compass updated" card and
// compass://whats-new.
//
// The version seen is the Local State pref compass.whats_new_seen_version.
// On a first run (or the first one with this feature) it's just set: nothing
// to tell. When the running version is newer, the notes are fetched from
// compassbrowser.org a little after startup, again every hour until they
// include this version, and the card shows once they do, if a release since
// has a lead. Opening the page, or closing the card, marks this version
// seen, in every window. The page shows the same releases until the browser
// quits.
class WhatsNew {
 public:
  class Observer : public base::CheckedObserver {
   public:
    // Whether the card shows, or what it says, may have changed.
    virtual void OnWhatsNewChanged() = 0;
  };

  // What compass://whats-new shows.
  struct Notes {
    Notes();
    Notes(Notes&&);
    Notes& operator=(Notes&&);
    ~Notes();

    // The version seen before this one; empty when the page shows just the
    // running release.
    std::string from_version;
    // The running version; empty in dev builds.
    std::string to_version;
    // Newest first.
    std::vector<Release> releases;
  };
  using NotesCallback = base::OnceCallback<void(std::optional<Notes>)>;

  // The browser's, made on first use (UI thread).
  static WhatsNew& Get();
  // Makes Get() return |whats_new| instead, until it's called with null.
  static void SetForTesting(WhatsNew* whats_new);

  // |version| is the running Compass's (empty in dev builds, which never
  // show the card but can open the page). A null |url_loader_factory| uses
  // the browser process's. Reads and updates Local State's pref.
  WhatsNew(std::string version,
           scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory);
  WhatsNew(const WhatsNew&) = delete;
  WhatsNew& operator=(const WhatsNew&) = delete;
  ~WhatsNew();

  // The card's line (the newest lead since the version seen) while it
  // should show: the notes are in, the About page's "Show updates in the
  // sidebar" switch is on, and this version isn't seen yet.
  std::optional<std::string> CardLead() const;

  // This run is the first of a newer version than the last run's (the card
  // may show): other startup questions wait for a later run. Not "until the
  // card is seen": someone who never opens it would never be asked them.
  bool UpdatedThisRun() const { return updated_this_run_; }

  // Opening the page or closing the card: this version is seen.
  void MarkSeen();

  // The page's notes, fetched if they aren't yet; nullopt if they can't be.
  void GetNotes(NotesCallback callback);

  // Fetches the notes now instead of after the startup delay (tests).
  void FetchNow();

  void AddObserver(Observer* observer);
  void RemoveObserver(Observer* observer);

 private:
  bool IsSeen() const;
  void Fetch();
  void OnDownloaded(std::optional<std::string> body);
  Notes BuildNotes() const;
  void NotifyChanged();

  const std::string version_;
  const scoped_refptr<network::SharedURLLoaderFactory> url_loader_factory_;
  // The version seen when the browser started, if older than version_.
  std::string since_;
  bool updated_this_run_ = false;
  std::optional<std::vector<Release>> notes_;
  std::unique_ptr<network::SimpleURLLoader> loader_;
  std::vector<NotesCallback> pending_callbacks_;
  base::OneShotTimer fetch_timer_;
  base::ObserverList<Observer> observers_;
  base::WeakPtrFactory<WhatsNew> weak_factory_{this};
};

}  // namespace compass::whats_new

#endif  // COMPASS_BROWSER_WHATS_NEW_WHATS_NEW_H_
