// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/components/omnibox/bang_provider.h"

#include <string>

#include "base/strings/utf_string_conversions.h"
#include "compass/components/omnibox/bangs.h"
#include "components/omnibox/browser/autocomplete_input.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "components/omnibox/browser/autocomplete_match_classification.h"
#include "components/omnibox/browser/autocomplete_provider_client.h"
#include "components/prefs/pref_service.h"
#include "components/search_engines/template_url.h"
#include "components/search_engines/template_url_service.h"
#include "ui/base/page_transition_types.h"

namespace compass {

BangProvider::BangProvider(AutocompleteProviderClient* client)
    : AutocompleteProvider(AutocompleteProvider::Type::kBuiltin),
      client_(client) {}

BangProvider::~BangProvider() = default;

bool BangProvider::Enabled() const {
  PrefService* prefs = client_->GetPrefs();
  // Unit tests' clients may not register Compass's prefs.
  return !prefs || !prefs->FindPreference(bangs::kEnabledPref) ||
         prefs->GetBoolean(bangs::kEnabledPref);
}

void BangProvider::Start(const AutocompleteInput& input,
                         bool minimal_changes) {
  matches_.clear();
  // Synchronous: the classifier (paste and go, drops) gets it too.
  if (input.IsZeroSuggest() || !Enabled()) {
    return;
  }
  const std::optional<bangs::ParsedBang> parsed =
      bangs::ParseBang(input.text());
  if (!parsed) {
    return;
  }

  GURL url;
  std::u16string name;
  if (const bangs::Bang* bang = bangs::FindBang(parsed->trigger)) {
    url = bangs::GetBangURL(*bang, parsed->query);
    name = base::UTF8ToUTF16(bang->name);
  } else if (TemplateURLService* service = client_->GetTemplateURLService();
             service && service->loaded()) {
    // The user's site search: "!wiki" for the shortcut "wiki".
    const TemplateURL* engine = service->GetTemplateURLForKeyword(
        base::ASCIIToUTF16(parsed->trigger));
    if (!engine || !engine->url_ref().SupportsReplacement(
                       service->search_terms_data())) {
      return;
    }
    if (parsed->query.empty()) {
      url = GURL(engine->url()).GetWithEmptyPath();
    } else {
      url = GURL(engine->url_ref().ReplaceSearchTerms(
          TemplateURLRef::SearchTermsArgs(parsed->query),
          service->search_terms_data()));
    }
    name = engine->short_name();
  }
  if (!url.is_valid() || !url.SchemeIsHTTPOrHTTPS()) {
    return;
  }

  // A suggested URL, not a search type: those need a search engine's
  // keyword, and the controller puts the engine's name in their description.
  AutocompleteMatch match(this, kRelevance, /*deletable=*/false,
                          omnibox::AutocompleteMatchType::kNavsuggest);
  match.destination_url = url;
  match.fill_into_edit = input.text();
  match.allowed_to_be_default_match = true;
  match.transition = parsed->query.empty() ? ui::PAGE_TRANSITION_TYPED
                                           : ui::PAGE_TRANSITION_GENERATED;
  // "cats" and "YouTube"; with no query, the site's front page.
  match.contents = parsed->query.empty() ? base::UTF8ToUTF16(url.spec())
                                         : parsed->query;
  match.contents_class = {ACMatchClassification(
      0, parsed->query.empty() ? ACMatchClassification::URL
                               : ACMatchClassification::NONE)};
  match.description = name;
  match.description_class = {
      ACMatchClassification(0, ACMatchClassification::DIM)};
  matches_.push_back(std::move(match));
}

}  // namespace compass
