# Release schedule

| Channel | When |
|---|---|
| **Canary** | Whenever there's a build, up to every day |
| **Beta** | Monday and Wednesday |
| **Stable** | Every Thursday |

What the channels are: [design/updates.md](design/updates.md), "Channels".

## The week

Chrome ships every Tuesday: a new major version one week, security fixes the
next. A Thursday release has both within two days.

| Day | What |
|---|---|
| Any day | **Canary** from `main` |
| Mon | **Beta**: a canary that held up, promoted. Its features are this Thursday's stable |
| Tue | Chrome ships |
| Wed | **Beta**: Monday's, with Chrome's new version and fixes only |
| Thu | **Stable**: Wednesday's beta, promoted |

- **Wednesday's beta** is built from a branch made at Monday's beta,
  `release/<date>`. It takes only fixes, each made on `main` first, so `main`
  stays open for features. It goes to canary, then beta, the same day.
- **Nothing to ship?** Skip a beta freely. Skip a stable only if Chrome had no
  security fixes that week.
- **No stable release from Friday to Sunday**, except an urgent fix.

## A new major version of Chromium

Every second week. The work can start on a branch when Chrome's early stable
is out, 13 days before ([rebasing.md](rebasing.md)), but `main` moves only on
the Thursday before Chrome's stable, once that day's Compass stable is out:

| Day | What |
|---|---|
| Thu | Stable on the old version; then `main` moves to the new one |
| Fri | First canary on it |
| Mon | First beta on it |
| Tue | Chrome's own stable |
| Thu | Compass stable on it |

So canary has it for six days, beta for three, and stable never needs an older
Chromium than `main` has, apart from an urgent fix in those days.

## Platforms

| | |
|---|---|
| Mac, Windows | as above |
| Linux | the same days. `release promote` doesn't cover it: package and publish it for each channel |
| Android | canary: closed testing, and the APK on GitHub. Beta: open testing. Stable: not started |
| iOS | canary: TestFlight, any day. No beta. Stable: sent to App Review on Thursday, the same day as the others, and out when Apple approves |

iOS uses the system's WebKit, so Chromium's dates don't matter there. Google
reviews Android releases too, so they can arrive later than the others.

## Before a release moves up

**To beta:** tests pass, it opens and updates on each platform it's for, and
no known crash at launch or loss of data.

**To stable:** the above, and
- new features had three days on beta, and the build itself a night (16
  hours);
- no new crash that keeps coming back in the reports;
- the manual checks: `tools/compass patches tests --manual`;
- the release alarm finds no missing fix (`tools/chrome_release_alarm.py`);
- the changelog is written, in the same commit for every platform.

If a feature fails, take it out and ship the rest: Chrome's security fixes
don't wait for the next Thursday.

## Urgent releases

| What | Stable within |
|---|---|
| A bug known to be exploited | 24 hours |
| Compass doesn't start, loses data, or can't update | 24 hours |
| Other security fixes in Chrome | 3 days (the release alarm's limit) |
| A crash many people get | 3 days |

These skip the waiting times, not the tests. Fix only that problem.

## What enforces it

- **`compass release` and `compass play`** refuse a release to stable from
  Friday to Sunday, one that wasn't on beta for 16 hours, one that lacks
  Chrome's security fixes, and one with no changelog entry. `--urgent
  "<reason>"` skips these; the reason is kept in the release folder on that
  machine (`urgent-releases.jsonl`), not in public.
- They refuse, on every channel and always, a release that would move anyone
  to an older Chromium.
- **`compass release next`** says what's on each channel and what's due this
  week.
- **`tools/release_reminder.py`** runs every morning on GitHub
  (`release-reminder.yml`) and posts to the release alarm's private Discord
  webhook when a beta, a stable release or a Chromium update is late.

The rules are in `tools/compass_tool/schedule.py`. **Not checked:** three days
on beta for new features, the tests, the manual checks, crash reports, and iOS.
For Linux, only the way to stable is checked, and the reminder doesn't see it.

## Never move people to an older Chromium

Beta and canary users also get stable releases, and the feeds compare only
Compass's version (`YYYYMMDD.HHMM`), not Chromium's. An urgent stable fix
built while beta or canary is on a newer Chromium (Friday to Wednesday, every
second week) would replace theirs. Then:

1. Give the stable fix the lower version, and a new canary (and beta, if it's
   on the newer Chromium too) with the same fix a higher one.
2. Publish the canary and the beta first, then the stable fix.

## Dates

From Chromium's calendar on 26 December 2026. It can move; check the next
version with
`curl -s 'https://chromiumdash.appspot.com/fetch_milestone_schedule?mstone=161'`.

| Chromium | `main` moves | First beta | Chrome stable | Compass stable | Next stable, with fixes |
|---|---|---|---|---|---|
| 160 | Thu 31 Dec | Mon 4 Jan | Tue 5 Jan | **Thu 7 Jan** | Thu 14 Jan |
| 161 | Thu 14 Jan | Mon 18 Jan | Tue 19 Jan | **Thu 21 Jan** | Thu 28 Jan |
| 162 | Thu 28 Jan | Mon 1 Feb | Tue 2 Feb | **Thu 4 Feb** | Thu 11 Feb |
| 163 | Thu 11 Feb | Mon 15 Feb | Tue 16 Feb | **Thu 18 Feb** | Thu 25 Feb |
| 164 | Thu 25 Feb | Mon 1 Mar | Tue 2 Mar | **Thu 4 Mar** | Thu 11 Mar |
| 165 | Thu 11 Mar | Mon 15 Mar | Tue 16 Mar | **Thu 18 Mar** | Thu 25 Mar |

**Before the first one:** what's on `main` now goes to canary by Monday
28 December and to beta on Wednesday 30 December, on Chromium 159. There's no
stable on 31 December: it would be the first with Safe Browsing and with
Certificate Transparency enforced, which need more than a day on beta.
