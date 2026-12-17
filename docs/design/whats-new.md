# What's new

After Compass updates itself, the sidebar says so with a "Compass updated"
card, and its What's new button opens `compass://whats-new`: what changed
since the version the user had before, in the website's look. Desktop
(macOS, Windows, Linux), iOS and Android ("iOS" and "Android" below).

## The notes

The release notes are the changelog's: `website/changelog/<platform>.html`,
written by hand for each release (website/README.md).
`tools/website/changelog_json.py` reads them and writes
`website/changelog/<platform>.json` beside them (`mac`, `windows`, `linux`,
`ios`, `android`),
the latest 40 releases, published with the rest of the site. Run it after
editing a changelog; `tools/tests/test_changelog_json.py` fails while a
JSON file is behind its page.

Each release has its version, channel, ISO date, Chromium version, lead
(`<p class="lead">`) and items. An item that starts with a `<strong>` title
is `{title, text}`, the text being what follows the title, capitalized; the
others have only text (fixes, footnotes). The notes are English in every
language; the page says so in the others.

Each item also has a **glyph**, the icon on its card: `data-glyph="…"` on
the changelog's `<li>`, else the script picks one from its words
(`GLYPH_RULES`: the title first, then the text; Spotify is `music`,
Downloads `download`), else `sparkle`. The page draws them from
`resources/sidebar/whats_new/glyphs.ts`, which maps each name to a Solar
icon ([icons.md](icons.md)); a name it doesn't know is a sparkle, so older
builds take newer names. The cards' scenes stay Compass's own drawings.

A release's **lead** decides whether it is news: a release without one
(most canaries' fixes) never brings up the card by itself, but the page
lists it with the next one that has one.

## When the card shows

`compass::whats_new::WhatsNew` (`browser/whats_new/`), one per browser
process, keeps the version the user last saw in the Local State pref
`compass.whats_new_seen_version`.

- **First run** (or the first with this feature), or the same version: the
  pref is just set. Nothing to tell.
- **A newer version:** twenty seconds after startup it fetches
  `https://compassbrowser.org/changelog/<platform>.json`, and again every
  hour while that file doesn't have the running version yet (the changelog
  is written after the release ships). Once it does, the card shows if a
  release after the version seen, up to the running one, has a lead; its
  line is the newest such lead.
- It follows the About pane's "Show updates in the sidebar" switch, as the
  "update ready" card does (docs/design/sidebar.md, "Update ready"), and
  sits under it.
- **What's new** opens the page (a singleton tab) and **×** closes the
  card: both mark the version seen, in every window. So does opening the
  page any other way.
- Dev builds have no version: no card, but the page works and shows the
  newest release.

The sidebar side: `Page.SetWhatsNew(lead?)` after the tree and on changes,
`PageHandler.ActOnWhatsNewNotice(kOpen | kDismiss)`, ignored unless the card
shows; the element is `compass-whats-new-notice`
(`resources/sidebar/whats_new_notice.ts`), styled by `update_notice.css`
with a glow and a sparkle badge.

## The page

`compass://whats-new` (`browser/ui/webui/whats_new/`, the page in the
sidebar's pak under `resources/sidebar/whats_new/`) replaces upstream's
`chrome://whats-new`, Google's, which is off in Compass builds.
`PageHandler.GetNotes()` returns the releases after the version seen when
the browser started, up to the running one, newest first (only the running
release when there was no update), or null when the notes can't be fetched:
the page then offers Try again.

- **Header:** a drifting aurora (three blurred lights in the accent, blue
  and violet); the newest lead in Instrument Serif italic, fading into the
  accent; how many releases and new things since, in big serif numerals; a
  drawing compass (the logo's kind, not a magnetic one) whose pencil draws
  a half circle in the accent once the notes are in, then follows the
  pointer anywhere on the page, drawing on or taking back the arc as it
  turns, and swings back when it leaves. The arc is always from its start
  to the pencil (`app.ts` moves both each frame).
- **Route:** the version the user had ("You were here"), each release
  since, and the running one ("You're here") as pins on a line that draws
  itself as the page opens; a pin scrolls to its release.
- **This release:** a bento grid. Each titled item is a card whose top is a
  picture: a small animated scene for its glyph
  (`resources/sidebar/whats_new/scenes.ts`: an equalizer for music, a
  player for video, a window floating over a page for picture-in-picture,
  keycaps for shortcuts, a flipping switch for settings, "Aa" turning into
  "文" for translation, and so on; the glyph alone, large, for a name without
  one), on the card's tint with a pattern that changes with it (dots, grid,
  diagonals, rings, crosses). The glyph itself sits beside the title. The first
  card is the big tile, two columns wide (and two rows tall beside three or
  more cards), its glyph huge and turned, its title in the serif. A light
  follows the pointer over a card, which lifts. Untitled items are a list
  under the cards.
- **Also new since your last version:** the releases in between, each with
  its lead, version, channel badge, date and Chromium version, fading up as
  they scroll in (a view timeline).
- **Footer:** a link to the platform's changelog.

The palette is compassbrowser.org's, light and dark; Geist and Instrument
Serif come from `website/fonts/`, packed under `/fonts/` (SIL Open Font
License, listed on the licenses page). The palette, the fonts' faces and
the page's base are Compass UI's `/compass_ui/site.css`, and the buttons
its `site_pill.css`, which compass://welcome shares
(`third_party/compass_ui/web`). With reduced motion nothing moves:
no aurora, no rising cards; the compass jumps to where it's going.

## Trying it

A dev build has no version and the notes aren't published until the
website is, so two switches stand in:

```sh
python3 -m http.server -d website 8000 &
Compass --compass-whats-new-notes=http://localhost:8000/changelog/mac.json \
    --compass-whats-new-version=20261201.0953
```

The version switch only applies to builds without a version. Set the
version seen with Local State's `compass.whats_new_seen_version` (an older
one brings the card; a first run only records it), or open
`compass://whats-new` directly.

## iOS

The same notes (`ios.json`, from `website/changelog/ios.html`) and rules,
in SwiftUI.

- **Version.** The build number, `YYYYMMDD.HHMM` (`compass ios archive`);
  a development build's is "1": no card, but the sheet shows the newest
  release. The version seen is UserDefaults `WhatsNewSeenVersion`.
- **Rules** in `CompassModel`'s `WhatsNew` (the desktop's
  `whats_new_notes.cc`: parsing, the releases between two versions, the
  newest lead, what a launch does), tested in `WhatsNewTests`.
- **The card.** `WhatsNewModel` (`App/Model`, one per app, in
  `AppServices`): after an update, 5 s after launch and then every hour
  until `ios.json` has the running version, the sidebar shows "Compass
  updated" with the newest lead above the space switcher
  (`WhatsNewNotice`), if a release since has one. What's New opens the
  sheet, × closes the card; both mark the version seen, as does opening the
  sheet from Settings.
- **The sheet** (`WhatsNewView`, from the card, or Settings → What's New
  at any time): the page's parts, natively. An aurora behind (still with
  reduced motion); the desktop's drawing compass, the same picture
  (`DrawingCompass`: disc, rings, arm, the arc from 9 o'clock to the
  pencil), whose arm follows a finger on it instead of the pointer and
  swings back when let go; "Compass updated", the newest lead in the serif, and the counts;
  the route ("You were here" … "You're here", scrolled to its end; a pin
  scrolls to its release); this release's titled items as cards (the
  first full width, its glyph large and turned; the others two to a row),
  each with its glyph as an SF Symbol (`WhatsNew.symbol(for:)`; unknown
  names are a sparkle) that bounces now and then, on a tint and pattern
  (dots, grid, diagonals, rings, crosses); untitled items as a list; the
  releases in between, fading up as they scroll in; the changelog's link
  (`compassbrowser.org/changelog/ios`), and "The release notes are in
  English." in other languages.
- **Trying it:** serve the site (`python3 -m http.server -d website
  8000`), then launch with `-CompassWhatsNewNotes
  http://localhost:8000/changelog/ios.json -CompassWhatsNewVersion
  20261130.1909 -WhatsNewSeenVersion 20261124.1600` (an argument wins over
  the stored value), and `-CompassWhatsNew YES` to open the sheet.

## Android

The same notes (`android.json`, from `website/changelog/android.html`) and
rules, in Compose (`android/java/src/it/cipi1965/compass/shell/`).

- **Version.** `versionName` stays Chromium's (the user agent, the Web
  Store), so the version is the one the Play `versionCode` stands for:
  `WhatsNew.versionFromCode()`, the inverse of `play.py`'s
  `version_code()` (`1263181530` is `20261114.1530`). A development build
  carries Chromium's code: no card, but the screen shows the newest
  release. The version seen is in the `compass_whats_new` preferences.
- **Rules** in `WhatsNew.kt` (the desktop's and iOS's), tested in
  `WhatsNewTest` (`compass_junit_tests`).
- **The card.** `WhatsNewModel` (one per app, started by the first
  window's `CompassBar`): after an update, 5 s after launch and then every
  hour until `android.json` has the running version, every window's
  sidebar shows "Compass updated" with the newest lead above the bar of
  spaces (`WhatsNewNotice`). What's New opens the screen (the sidebar, a
  sheet in its own window, closes first), × closes the card; both mark the
  version seen, as does opening the screen from Settings.
- **The screen** (`WhatsNewScreen`, `WhatsNewUi.kt`; the sidebar's card,
  or Settings → General → What's New at any time): the iOS sheet's parts,
  with the desktop's drawing compass drawn from its SVG's numbers and
  eased as `app.ts` eases it (`ARM_EASE_MS`), following a finger on it.
  Glyphs are Material Symbols (`WhatsNew.symbol()`). Full Changelog opens
  `compassbrowser.org/changelog/android` in a new Compass tab, closing
  Settings if they're under it.
- **Trying it:** the desktop's switches in Chrome's command-line file
  (`adb root`, then `_ --compass-whats-new-notes=… --compass-whats-new-seen=20261120.2050`
  in `/data/local/tmp/chrome-command-line`): `--compass-whats-new-seen`
  stands in for the version seen (a release build's preferences can't be
  edited from adb), `--compass-whats-new-version` for a development
  build's version. Serve the site to the device with `adb reverse`.

## Tests

`WhatsNewNotesTest.*` (compass_unittests: parsing, which releases),
`WhatsNewBrowserTest.*` (compass_browsertests: first run, the card, the
switch, marking seen, failures), `tools/tests/test_changelog_json.py`,
iOS `WhatsNewTests` (CompassModelTests), Android `WhatsNewTest`
(compass_junit_tests).
