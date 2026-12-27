# Compass compared with other browsers

How Compass compares with Arc, its successor Dia, and the browsers people
move to from Arc. Written on 10 November 2026; every column updated on
27 December 2026, though not every cell could be checked again. Other browsers
change quickly, so check their sites before relying on a cell.

- The Compass column comes from this repository's code (`main`).
- The Crest, Ardia, Cra and Lilo columns come from their repositories, sites
  and release notes.
- The Aven column comes from its repository, releases and site, for the Mac:
  1.0.1, with what only its nightly builds have marked.
- The Phi column is its Mac version, not the Windows and Linux previews.
- The Arc column is Arc as it was until it shut down.
- The other columns come from the vendors' sites, release notes and help
  pages, and public reviews.

✅ yes · ~ partial or different · ❌ no · ? not confirmed by any source found ·
— not applicable

## Arc's status

Arc **stopped working on 22 December 2026**, as The Browser Company had
announced on 22 October. The Mac and Windows apps get no more updates and open
to a signed-out screen, which can only export tabs as a list of links. All
accounts were deactivated, and their personal data is deleted within 30 days.
Arc Search lost its AI features, sign-in and tab sync on 23 November: on
iPhone it still works as a simple browser, and on Android it left Google Play
on 22 December. The team's successor is Dia, on Mac and, since October 2026,
Windows (The Browser Company is part of Atlassian since October 2025).

## Platform and basics

| Browser | Engine | Platforms | License / price | Status |
|---|---|---|---|---|
| **Compass** | Chromium | macOS 13+ (stable), Windows 10/11 (stable), Linux (stable, Flatpak with updates), iPhone and iPad (App Store, beta on TestFlight), Android (Google Play testing) | BSD-3-Clause, free | Active |
| **Crest** | Chromium by default on Mac, WebKit for any site; Chromium on Windows; WebKit only on iPhone/iPad | macOS 15+ (Apple silicon and Intel), Windows (x64, alpha), iPhone, iPad (iOS 26.1+) | MPL-2.0, free | Stable on Mac (0.14); Windows in development releases |
| **Ardia** | Chromium (Helium's patches); WebKit on the Mac for streaming sites and any site you choose | macOS 14+ (Apple silicon and Intel), Windows 10/11 (x64 and Arm, not signed yet), Linux (x64 and Arm); iPhone (TestFlight), Android (APK) | GPL-3.0 (its own code Apache-2.0), free | Active (0.2.53) |
| **Cra** | Chromium; WebKit on the Mac for DRM pages and any site you choose, and on iPhone/iPad | macOS 14+ (Apple silicon and Intel), iPhone and iPad (App Store, iOS 17+) | MIT, free | Stable (1.0.6) |
| **Aven** | Chromium; WebKit for protected video on the Mac in nightly builds | macOS 14+ (Apple silicon); Windows, Linux, iPhone and iPad in its code, not released | MPL-2.0, free | Early (1.0.1, first release 21 December 2026) |
| **Arc** | Chromium | Was on macOS and Windows; Arc Search still on iPhone, off Google Play | Free, closed | Shut down on 22 December 2026 |
| **Dia** | Chromium | macOS (Apple silicon), Windows | Free browser without AI; AI plans at $10 and $100 a month; closed | Active; iOS and Android planned for 2027 |
| **Phi** | Chromium, native AppKit/SwiftUI shell | macOS 14+ (Apple silicon); Windows and Linux technical previews | Apache-2.0 app (its Chromium build is not published), free | Active (2.23) |
| **Zen** | Firefox | macOS, Windows, Linux | MPL-2.0, free | Active (1.28b) |
| **Vivaldi** | Chromium | Desktop, Android, iOS | Free, UI closed | Active (8.3) |
| **Edge** | Chromium | Windows, macOS, Linux, Android, iOS | Free, closed | Active (159) |
| **Lilo** | WebKit (runs Chrome extensions) | macOS 26+ | MIT, free | Beta (0.21) |
| **Orion** | WebKit (runs Chrome and Firefox extensions) | macOS, iPhone, iPad; Linux beta, no updates since 2 Oct 2026 | Free, paid Orion+, closed; Linux and Windows code Apache-2.0 | Active on Mac (1.1.6) and iPhone; Kagi stopped Linux and Windows in October 2026 |

## Features

| Feature | Compass | Crest | Ardia | Cra | Aven | Arc | Dia | Phi | Zen | Vivaldi | Edge | Lilo | Orion |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| **Sidebar and tabs** | | | | | | | | | | | | | |
| Spaces with themes | ✅ colors, gradients, grain, emoji or icons | ✅ Crest Studio emblems, gradients | ✅ gradients, grain, blur | ✅ emoji or symbol, accent colors, noise | ✅ colors, gradients, grain, opacity, icons | ✅ | ✅ profiles as spaces, color themes | ✅ colors, gradients, noise, icons or emoji | ✅ | ~ workspaces with icons; themes are for the whole browser | ~ workspaces with a color | ✅ | ~ profiles and tab groups |
| Separate profile / cookies per space | ✅ switched in the same window | ✅ plus Sub-Spaces that share sign-ins | ✅ spaces are profiles; profiles can share data | ✅ spaces sit on profiles | ✅ spaces share a profile or have their own | ✅ | ✅ spaces are profiles | ✅ | ✅ containers | ❌ | ❌ | ✅ | ~ containers per tab or site; profiles run as separate apps |
| Locked private spaces | ~ incognito lock on iOS and Android | ✅ Face ID / Touch ID | ? | ~ a Touch ID lock in its code, not released | ✅ encrypted, Touch ID or password, recovery key; Mac | ❌ | ? | ? | ✅ any space; Touch ID, Windows Hello or password; hidden, not encrypted as far as its notes say | ❌ | ❌ | ~ private spaces; folders lock with a password or Touch ID | ~ private tabs lock on iPhone and iPad |
| Favorites shared across spaces | ✅ or separate for each space, as an option | ~ a Sub-Space group's pinned tabs | ~ Top Apps, between profiles that share data | ✅ per profile | ~ an option, in nightly builds; otherwise per space | ✅ | ? | ✅ per space, per profile or everywhere | ✅ Essentials | ~ | ❌ | ❌ per space | ~ windows share pinned tabs; tab groups keep their own |
| Pinned tabs in nested folders | ✅ in Pinned and Today | ✅ | ✅ nested groups; folders in Top Apps | ✅ in Pinned and Today | ~ one level; nested in nightly builds | ✅ | ✅ nested groups, 8 levels | ✅ bookmarks in nested folders; tab groups | ✅ | ~ stacks | ~ groups | ✅ | ~ pinned tabs, tab groups |
| Pinned tabs go back to their pinned URL | ✅ from the menu or a double-click on the favicon; pinned tabs keep their page's icon; favorites show the site they moved to | ✅ from the menu or a double-click on its saved-location mark | ✅ ⌘↩ or the hover card; a double-click on a Top App | ✅ from the menu; a double-click on a favorite; at launch, as an option | ✅ from the menu | ✅ | ✅ | ✅ a double-click | ✅ | ? | ? | ✅ from the menu, or when reopened | ✅ when you switch back to them |
| Auto-archive of unused tabs | ✅ Today, 12 h default | ✅ Space cleanup, 12 h–30 days | ✅ 12 h–30 days or custom | ✅ Today, 12 h–180 days | ✅ 12 h–30 days, per profile | ✅ | ✅ cleans up unused tabs, 8 h as an option | ✅ 12 h–30 days, off by default | ❌ | ❌ | ❌ | ✅ 12 h | ❌ planned |
| Rename tabs, mute entries, undo close | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ mutes by site | ✅ | ✅ | ✅ | ~ | ✅ | ✅ |
| Split view | ✅ up to 4 panes, side by side, stacked or in a grid | ✅ 2–4 panes, side by side | ✅ up to 3, side by side or stacked | ✅ up to 4, side by side or stacked | ✅ up to 4, side by side, stacked or a grid | ✅ up to 4 | ✅ tabs, chats and notes as panes | ✅ up to 4, side by side or stacked | ✅ up to 4 | ✅ tiling | ✅ | ✅ up to 4 | ❌ planned |
| Tree-style tabs | ✅ a page's background links go under it, as deep as they go; collapsible; or a flat list; desktop, iOS and Android | ~ | ~ ⌘-click groups a link with its opener | ~ nested folders; ⌘-clicked links grouped with their page, as an option | ~ a page's links open next to it, as a group, in nightly builds | ~ | ~ nested groups, made by hand | ❌ | ~ | ~ | ❌ | ~ | ✅ vertical tree tabs |
| Custom shortcuts | ✅ can come before the page's | ✅ | ✅ mouse buttons too | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ✅ | ❌ | ✅ | ~ through macOS's settings |
| Ctrl+Tab in recently used order | ✅ with cards of each tab's preview; W closes one; can be turned off | ✅ with previews; W closes one; can be turned off | ✅ with page previews; can include every space | ✅ with cards, across spaces or in one; W closes one | ✅ as a list or a gallery | ✅ tab switcher | ✅ last 5 tabs | ✅ last 5 tabs, across spaces as an option | ✅ an option | ✅ with previews | ? | ✅ across spaces, an option | ✅ an option |
| Select several tabs and act on them together | ✅ Shift+click and Cmd/Ctrl+click: pin, mute, move to a space, new folder, drag, close as one undo; desktop | ✅ save, group, move, archive, pin, drag; iPhone and iPad too | ✅ | ✅ | ✅ move or close | ✅ | ✅ group, bookmark, copy links | ✅ group, split, move to a space, close | ✅ | ✅ | ✅ | ~ in its code, not released | ❌ planned for 1.2 |
| Cmd+D pins or unpins the tab, as in Arc | ✅ desktop; Android, iPhone and iPad with a keyboard | ✅ | ~ ⌥⇧⌘D; ⌘D bookmarks, can be changed | ✅ | ✅ | ✅ | ~ Cmd+Shift+D pins to Favorites | ❌ bookmarks | ~ Cmd+Shift+D | ? | ❌ bookmarks | ~ with its Arc shortcuts preset | ? |
| **Arc-style extras** | | | | | | | | | | | | | |
| Command bar, no toolbar | ✅ a toolbar as an option; a compact mode | ✅ | ✅ | ✅ | ✅ | ✅ | ~ | ✅ in one of its layouts | ✅ | ✅ Quick Commands | ❌ | ✅ | ~ Focus Mode hides the toolbar; no command bar |
| Start page for new tabs | ✅ an option: empty, a picture or a website (otherwise New Tab opens the command bar); desktop | ~ at launch and after closing a tab; New Tab opens the command bar on the Mac | ✅ a New Tab page, your own address, or the command bar | ✅ an option: its home page or a web page | ❌ New Tab opens the command bar | ❌ New Tab opens the command bar | ✅ command bar, shortcuts, suggestions | ✅ search or ask, widgets | ~ New Tab opens the address bar; Firefox's page through about:config | ✅ | ✅ | ~ command bar over a blank tab; an extension can replace it | ✅ |
| Peek (preview a link without a tab) | ✅ can be moved, resized and opened in a split | ✅ | ✅ | ✅ | ✅ Quick View | ✅ | ✅ | ✅ Peek View | ✅ Glance | ~ on Android; a follower tab beside the page on desktop | ❌ | ✅ | ✅ link preview |
| Small windows for links from other apps | ✅ macOS, Windows, Linux | ✅ Quick Window | ✅ Little Ardia | ✅ Little Window | ✅ Glance | ✅ Little Arc | ❌ planned | ✅ Kiosk | ✅ Little Zen | ❌ | ❌ | ✅ Little window | ✅ link preview from any app |
| Link routing to spaces (Air Traffic Control) | ✅ links from other apps, by domain; desktop, iPhone, iPad and Android | ✅ | ✅ | ✅ | ✅ Traffic Control, by host, URL or text | ✅ | ✅ Link Rules to profiles | ✅ URL Rules | ✅ Space Routing | ✅ Workspace Rules, by URL | ~ chosen sites open in a chosen profile | ✅ | ~ sites to containers |
| Auto picture-in-picture | ✅ including Teams, Meet and Zoom calls; iPhone and iPad on leaving the app; any region of a page, live | ✅ | ✅ videos and calls (Meet); Mac and Linux | ✅ including Meet | ✅ video, and calls whose site offers its own window (Meet, Zoom) | ✅ | ✅ videos and meetings; Mac | ✅ video | ~ an option, off by default | ? | ~ | ✅ videos and calls | ✅ videos, set per site |
| Live folders | ✅ JavaScript plugins (RSS, GitHub, web list, calendar); plugins also show a tab's content in its hover card (Google Calendar's next events, GitHub's notifications) and unread counts on tabs; Claude can write them | ❌ planned | ✅ GitHub and Bitbucket pull requests, Notion, Confluence, Drive, meetings; plugins | ✅ JavaScript plugins (GitHub, GitLab, Jira, Azure DevOps, RSS, Google Docs, Notion), your own as a ZIP | ✅ GitHub, GitLab, Linear, Jira, feeds; no plugins | ✅ | ✅ GitHub pull requests, Notion, Google Drive, Confluence | ❌ | ✅ GitHub, RSS | ~ feed reader | ❌ | ❌ | ? |
| Per-site CSS/JS (Boosts) | ✅ by hand or by AI, synced; Zap elements from the command bar; desktop and iOS; on Android made by AI only | ❌ | ~ TypeScript userscripts | ✅ Zap, share links, a gallery | ~ CSS; JavaScript and hiding elements in nightly builds | ✅ | ❌ | ❌ | ✅ Boosts (CSS, JavaScript, Zap, share links), Mods | ❌ | ~ Remix: appearance controls or an AI prompt, no code | ❌ | ~ Page Tweaks: font, dark mode, remove elements; no CSS |
| Share spaces and folders with other people | ✅ spaces, folders and easels; invite links or email; end-to-end encrypted | ? | ~ folders through a shared iCloud Drive or Dropbox folder | ~ a link to a copy of a folder or an easel | ~ copies a space's links as text | ✅ | ~ exports tabs and groups as Markdown | ? | ~ a link to a copy, for 30 days | ~ copies a workspace's links as text | ❌ removed from Workspaces in 2026 | ? | ? |
| Development mode for a site | ✅ no cache on reload, full address bar, DevTools buttons; on for localhost by default; desktop and iOS | ✅ a toolbar on localhost by itself, viewport sizes, DevTools; Mac | ❌ removed in 0.2.47, to return as a plugin | ✅ | ~ a developer toolbar | ✅ | ? | ? | ✅ a toolbar with the full URL and DevTools; on for localhost by default | ? | ? | ? | ? |
| Screenshots of a region or the full page | ✅ copied or saved; desktop | ✅ copied; Mac | ✅ an area, an element or the full page | ✅ | ✅ region; full page in nightly builds | ✅ | ? | ✅ both, with an editor | ✅ | ✅ | ✅ | ✅ with an editor | ~ full page |
| Notes / canvas (Easels) | ✅ text, shapes, drawing, images, links, page captures (refreshed while a board is open, desktop); synced; imported from Arc; desktop, Android and iOS | ❌ | ❌ | ✅ Easels, Mac | ~ Folio, in nightly builds; Mac | ✅ | ~ a note pane in splits; Mac | ❌ | ❌ | ✅ | ❌ | ❌ | ~ text and Markdown notes |
| Translucent sidebar | ✅ per space, macOS and Windows 11 | ✅ Ultra Thin to Ultra Thick | ✅ | ✅ an option | ✅ | ✅ | ? | ✅ | ✅ blur, transparency | ~ over the theme's background, not the desktop | ❌ | ✅ per space | ✅ on recent macOS |
| **Web content** | | | | | | | | | | | | | |
| Chrome extensions, desktop / phone | ✅ / ✅ | ✅ / ❌ | ✅ / ❌ | ✅ / ❌ | ✅ / ❌ | ✅ / ❌ | ✅ / ❌ | ✅ / ❌ | ❌ Firefox add-ons | ✅ / ✅ Android | ✅ / ~ a selection | ✅ / ❌ | ✅ / ✅ also Firefox add-ons |
| Built-in ad blocker | ✅ EasyList, EasyPrivacy and cookie banners on desktop, Android and iPhone; your own lists on desktop and Android (docs/design/ad-blocker.md) | ✅ both engines, your own lists; Mac, iPhone, iPad | ✅ uBlock Origin, cookie banners, your own lists | ✅ cookie banners, your own lists, uBlock Origin as an option; Mac and iPhone | ✅ EasyList and EasyPrivacy | ❌ | ✅ ads and trackers, on by default | ✅ per profile, off by default; cookie banners, your own lists | ~ offers uBlock Origin at setup | ✅ | ~ | ✅ | ✅ |
| Reader mode, on-device translation | ✅ Reader mode; on-device translation on desktop, Android, iPhone and iPad (Firefox's models, and Apple's on iOS) | ✅ Reader on WebKit pages, translation in both engines | ✅ Reader; on-device translation on macOS 26 | ✅ Reader; on-device translation on macOS 15+ and iPhone | ✅ Reader; translates its text only, macOS 15+ | ❌ | ? | ~ Reader View | ✅ | ✅ | ✅ | ✅ | ✅ on-device on macOS 26+ |
| Full-quality DRM video | ✅ FairPlay through WebKit on the Mac (Netflix up to 1080p), PlayReady as Edge on Windows 11 (Netflix 1080p; Disney+ and Prime Video as they play in Edge); sites whose Widevine fails move there by themselves; Linux: Widevine L3, as Chrome on Linux (Netflix, Disney+) | ✅ FairPlay through WebKit | ~ FairPlay through WebKit on the Mac; Widevine L3 on Linux | ✅ FairPlay through WebKit when Widevine fails | ❌ no Widevine; nightly builds can switch a site to WebKit by hand (Netflix unverified) | ✅ | ✅ | ~ Widevine since 2.13 | ~ Widevine since 1.28 | ✅ | ✅ | ~ FairPlay, no Widevine | ~ FairPlay |
| Mail, calendar, web panels | ~ hover cards on tabs, from plugins (Google Calendar, GitHub) | ❌ | ~ calendar preview on hover and meeting alerts, from the Mac's Calendar | ~ preview cards on favorites (Gmail, Outlook, Google Calendar…) | ~ previews on favorites (Gmail, Outlook, calendars…) | ❌ | ~ calendar previews on hover | ~ previews on pinned tabs (Gmail, Google Calendar, Linear, Notion) | ~ previews on pinned tabs (Gmail, Google Calendar, Notion, Figma) | ✅ | ~ sidebar apps, being retired | ❌ | ? |
| VPN for a space | ❌ | ❌ | ❌ | ❌ | ✅ through your own company gateway (AnyConnect, GlobalProtect, Fortinet…); Mac | ? | ? | ❌ | ? | ? | ~ Secure Network, for the whole browser | ❌ | ? |
| **AI** | | | | | | | | | | | | | |
| AI chat panel that reads and acts on the page | ✅ Claude, OpenAI, Gemini or any OpenAI-compatible server, with developer tools (network, elements, storage, performance) when allowed; god mode for settings and extensions | ❌ | ❌ on desktop, by choice; summaries on the phone | ~ Ask on Page reads it, Apple Intelligence | ❌ | ~ Arc Max | ✅ | ✅ | ❌ | ❌ by choice | ✅ Copilot | ~ your own agents (Claude Agent, Codex, Gemini CLI) in a tab | ~ page summaries, with a Kagi subscription |
| Agent across tabs and windows | ✅ desktop, iPhone, iPad and Android; off by default | ❌ | ~ outside agents through MCP or its command line | ❌ | ❌ | ❌ | ✅ also scheduled tasks | ✅ | ❌ | ❌ | ~ Copilot Cowork, a preview for personal accounts | ~ your own agents, in the tabs of their folder | ❌ by choice |
| MCP server for coding agents | ✅ macOS and Windows | ✅ Mac, per chosen space | ✅ through its command line; macOS, Windows, Linux | ✅ Mac, added to each agent's settings | ❌ | ❌ | ? | ~ a skill and command line instead | ❌ | ❌ | ❌ | ✅ | ? |
| Own API key, Bedrock/Vertex, or Claude subscription via Claude Code | ✅ also OpenAI and Gemini keys, a ChatGPT plan, and local models (Ollama, LM Studio) | — | ~ ChatGPT plan or Gemini Nano, phone only | ❌ Apple Intelligence only | — | ❌ | ❌ | ~ own keys (OpenAI, OpenRouter, compatible), a ChatGPT plan, local models | — | — | ❌ | ~ your own subscriptions, through agents on the Mac; no API keys | — no built-in AI |
| AI memory across sessions | ✅ desktop, iPhone, iPad and Android, synced end-to-end encrypted, each save shown with Undo | ❌ | ❌ | ❌ | ❌ | ❌ | ✅ | ✅ kept on the Mac | ❌ | ❌ | ✅ Copilot Journeys, off by default | ❌ | — no built-in AI |
| **Sync and devices** | | | | | | | | | | | | | |
| Sync | ✅ no account, end-to-end encrypted, self-hostable (with company sign-in, OIDC); a space can stay on one device | ✅ iCloud; passwords through iCloud Keychain | ✅ no account, end-to-end encrypted, through a synced folder (iCloud Drive, Dropbox, NAS) | ✅ no account, through iCloud or a synced folder; sidebar, settings and easels | ❌ a workspace backup file, by hand | Arc account (closed 22 December 2026) | account, end-to-end encrypted; Mac and Windows | Phi account, end-to-end encrypted; Mac | Mozilla account, end-to-end encrypted; spaces as an option | Vivaldi account, end-to-end encrypted | Microsoft account | ❌ by choice | ✅ through iCloud; Mac, iPhone and iPad |
| Send tab to phone | ✅ | ? | ✅ | ~ Handoff | ❌ | ❌ | ? | ? | ✅ | ✅ | ✅ | ❌ no phone app; a QR code of the page | ~ Handoff and synced tabs |
| Phone app with the same spaces | ✅ iPhone and iPad (App Store), Android (beta, Google Play open testing) | ✅ iPhone and iPad (App Store) | ~ iPhone (TestFlight) and Android (APK), with the computer's spaces and tabs | ~ iPhone and iPad (App Store), Arc Search-style, with the Mac's spaces | ❌ an iPhone and iPad app in its code, not released | ~ Arc Search was separate; still on iPhone, without sync | ❌ planned for 2027 | ❌ | ❌ | ~ Android and iOS; no mention of workspaces there | ~ Android and iOS; workspaces last seen behind a flag on Android (2025) | ❌ | ✅ iPhone and iPad |
| **Moving in** | | | | | | | | | | | | | |
| Import | Arc (macOS, Windows): profiles, cookies, sidebar, archive; Chrome, Edge, Brave, Vivaldi, Dia, Ardia, Cra, Crest, Yab: also as a whole new profile, cookies included (Yab's Chromium ones); Chrome, Edge, Brave, Vivaldi, Dia, Ardia, Firefox, Zen, Safari, Cra, Crest, Yab (Safari, Cra and Yab macOS; Crest macOS and Windows): bookmarks, open tabs, history, passwords, Zen, Vivaldi, Dia, Ardia, Cra, Crest and Yab spaces, Safari tab groups | Arc, Zen, Chrome, Safari, Firefox, Brave, Edge, Vivaldi, Opera, Dia, Comet and more | Arc spaces, splits, rules and archive; Dia's sidebar; Zen spaces; Chrome, Edge, Brave, Opera, Vivaldi, Helium, Aside, Island, Firefox, Safari and more: bookmarks, history, tabs, passwords, cookies, extensions | Arc (Boosts too), Ardia, Crest, Phi and Yab spaces and sign-ins; Zen spaces; Dia, Chrome, Brave, Edge, Opera, Vivaldi, Helium: tabs, bookmarks, history, passwords, sign-ins, extensions; Firefox; Safari's export file | Arc spaces, favorites, pins, tabs, history, passwords, cookies; Zen's layout; Dia's sidebar from its export; Chrome, Brave, Opera, Vivaldi, Dia: bookmarks, history, passwords, cookies, extensions; Firefox; Safari bookmarks | — | Arc: profiles, folders, passwords, extensions; Chrome and other browsers | Arc and Zen with spaces; Chrome, Dia, Safari, a bookmarks file | Arc and Dia spaces and profiles; bookmarks, history, passwords from other browsers | ~ | ~ | Arc and Zen spaces; Safari, Firefox and Chromium browsers: bookmarks, open tabs, history, sign-ins, extensions; no passwords | Arc (with spaces), Safari, Chrome, Firefox, Brave, Edge, Opera: bookmarks, history, passwords |
| Export spaces | ✅ a bookmarks file any browser imports (desktop); plain-text tab lists on iPhone and iPad | ✅ a Crest archive (spaces, folders, tabs, history); Mac | ~ a bookmarks file | ✅ a bookmarks file (Mac); tab lists on iPhone | ~ a workspace backup file, for Aven only | ~ a list of links, still possible from its signed-out screen | ✅ tabs, profiles and groups as Markdown | ✅ a space's bookmarks as HTML | ? | ? | ? | ? | ? |
| Open source | ✅ | ✅ | ✅ | ✅ | ✅ | ❌ | ❌ | ✅ the app; not its Chromium build or server | ✅ | ~ | ❌ | ✅ | ❌ on Mac and iPhone; the stopped Linux and Windows versions are (Apache-2.0) |

## What only Compass has

As far as the sources show:

- Sync without an account, end-to-end encrypted, on a server anyone can run.
- An AI chat built in that runs on the user's own key (Anthropic, OpenAI,
  Gemini or a compatible server), a Claude subscription through Claude Code or
  a ChatGPT plan; the same tools as an MCP server.
- Live folders as JavaScript plugins meant to run on desktop, Android and
  iPhone; the same plugins show a tab's content when you hover it (your
  next Google Calendar events, your GitHub notifications) and unread counts
  on tabs, reading the page apart from it, and Claude can write new ones.
- Picture-in-picture for Teams, Meet and Zoom calls, with their controls.

## Compass and Crest

Crest is the closest project to Compass: also open source, also an Arc
replacement, also with spaces, Peek, small windows, splits and an MCP server.

Crest has, Compass doesn't:

- A WebKit engine for any site (Compass uses WebKit only for protected
  video, on the Mac).
- Import from a few more browsers (Opera, Comet and others).
- Private Spaces locked with Face ID or Touch ID, and Sub-Spaces.
- A layout to customize: the address field, tabs, buttons and spaces on any
  edge of the window.
- A Homebrew cask in Homebrew itself (Compass has its own tap).

Compass has, Crest doesn't:

- Linux and Android, and a finished Windows version (Crest's is an alpha,
  in development releases).
- Account-free, end-to-end encrypted, self-hostable sync (Crest uses
  iCloud).
- An AI chat panel in the browser (Crest has only the MCP server).
- Chrome extensions on the phone.
- Boosts, Easels, and live folders and tab previews from plugins.
- Favorites shared across all spaces, and splits stacked or in a grid.

## Gaps

Features other browsers have that Compass doesn't, checked against the code:

| Missing | Who has it | State in Compass |
|---|---|---|
| Android release | Vivaldi, Edge, Ardia (APK) | In open testing on Google Play (beta); production needs 12 testers for 14 days first |
| Locked private spaces | Crest, Aven (encrypted), Zen; Lilo locks folders | Only incognito locks, on iPhone, iPad and Android |
| A VPN for one space | Aven, on the Mac | No |
| WebKit for any site on the Mac | Crest, Ardia, Cra | Only for protected video |
| A layout with every part on any edge | Crest | The sidebar on either side, and an optional toolbar |

## Sources

- Arc: [farewell page](https://arc.net/),
  [TechCrunch](https://techcrunch.com/2026/10/22/arc-browser-sunsets-december-22-as-the-browser-company-doubles-down-on-dia/),
  [Android Authority](https://www.androidauthority.com/arc-browser-shutting-down-december-2026-3726900/),
  [CyberInsider](https://cyberinsider.com/arc-browser-to-stop-working-on-december-22-as-team-shifts-to-dia/),
  [Wikipedia](https://en.wikipedia.org/wiki/Arc_%28web_browser%29),
  [The Next Web](https://thenextweb.com/news/arc-browser-shut-down-browser-company-dia-data-deleted)
- Dia: [changelog](https://www.diabrowser.com/changelog),
  [plans](https://www.diabrowser.com/plans),
  [phone apps in 2027](https://piunikaweb.com/2026/11/16/dia-is-officially-coming-to-iphone-and-android-in-2027/),
  [TechCrunch](https://techcrunch.com/2025/11/03/dias-ai-browser-starts-adding-arcs-greatest-hits-to-its-feature-set)
- Crest: [crestbrowser.com](https://crestbrowser.com/),
  [engines](https://crestbrowser.com/guides/engines/),
  [sync](https://crestbrowser.com/guides/sync-across-devices/),
  [repository](https://github.com/crest-browser/Crest),
  [guides](https://crestbrowser.com/guides/),
  [release notes](https://crestbrowser.com/releases/),
  [releases](https://github.com/crest-browser/Crest/releases)
- Ardia: [ardia.dev](https://ardia.dev),
  [release notes](https://ardia.dev/release-notes),
  [repository](https://github.com/ardia-browser/ardia),
  [plugins](https://github.com/ardia-browser/plugins),
  [Dia feature parity](https://github.com/ardia-browser/ardia/blob/main/spec/dia-parity.md),
  [downloads](https://ardia.dev/downloads/)
- Cra: [crabrowser.app](https://crabrowser.app),
  [release notes](https://crabrowser.app/release-notes),
  [repository](https://github.com/crabrowser/cra),
  [releases](https://github.com/crabrowser/cra/releases),
  [App Store](https://apps.apple.com/app/id6834101298)
- Aven: [aven.space](https://aven.space/),
  [Space VPN](https://aven.space/docs/space-vpn),
  [repository](https://github.com/quiddance/aven),
  [Arc vs. Aven](https://github.com/quiddance/aven/blob/main/docs/ARC_COMPARISON.md),
  [releases](https://github.com/quiddance/aven/releases)
- Phi: [phibrowser.com](https://phibrowser.com/),
  [layouts](https://phibrowser.com/help/layouts/),
  [2.8.0](https://phibrowser.com/release-note/2.8.0),
  [2.10.0](https://phibrowser.com/release-note/2.10.0),
  [2.12.0](https://phibrowser.com/release-note/2.12.0),
  [2.13.0](https://phibrowser.com/release-note/2.13.0),
  [2.14.0](https://phibrowser.com/release-note/2.14.0),
  [2.17.0](https://phibrowser.com/release-note/2.17.0),
  [all release notes](https://phibrowser.com/release-note/),
  [help](https://github.com/phibrowser/help-center),
  [repository](https://github.com/phibrowser/phibrowser-mac)
- Zen: [release notes](https://zen-browser.app/release-notes),
  [Space Routing in 1.21b](https://alternativeto.net/news/2026/6/zen-browser-1-21b-adds-space-routing-and-updates-to-firefox-151-0-4/)
- Vivaldi: [workspaces](https://help.vivaldi.com/desktop/tabs/workspaces/),
  [8.2 on mobile](https://vivaldi.com/blog/vivaldi-on-mobile-8-2/),
  [8.3](https://vivaldi.com/blog/vivaldi-on-desktop-8-3/)
- Edge: [release notes](https://learn.microsoft.com/en-us/deployedge/microsoft-edge-relnote-stable-channel),
  [workspaces](https://support.microsoft.com/en-us/edge/getting-started-with-microsoft-edge-workspaces),
  [Remix](https://support.microsoft.com/en-us/edge/web-remix-in-microsoft-edge),
  [Secure Network](https://support.microsoft.com/en-us/edge/use-the-microsoft-edge-secure-network-to-protect-your-browsing)
- Lilo: [getlilo.app](https://getlilo.app/),
  [documentation](https://docs.getlilo.app/),
  [repository](https://github.com/Alexays/Lilo)
- Orion: [orionbrowser.com](https://orionbrowser.com/),
  [release notes](https://orionbrowser.com/updates/orion-release-notes.html),
  [help](https://help.kagi.com/orion/),
  [feedback forum](https://orionfeedback.org),
  [macOS features](https://orionbrowser.com/platforms/macos),
  [iOS features](https://orionbrowser.com/platforms/ios),
  [Orion+](https://orionbrowser.com/orionplus),
  [Linux and Windows update](https://blog.kagi.com/update-orion-linux-windows),
  [1.1 release](https://alternativeto.net/news/2026/6/orion-1-1-brings-multi-account-containers-page-translation-redesigned-settings-and-more/),
  [FOSS Force](https://fossforce.com/2026/08/no-ads-no-telemetry-no-ai-agent-orion-browser-does-linux/)
- Vivaldi and others:
  [Open Source Alternatives](https://www.opensourcealternatives.to/alternative-to/arc),
  [Tabbit migration guide](https://go.tabbit.com/browsers-with-workspaces-like-arc)
