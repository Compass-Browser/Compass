# Updating Chromium

Compass follows Chrome stable. Expect a new major version every 2 weeks and
security respins in between. Security respins should ship within days
([release-schedule.md](release-schedule.md) has the dates).
[security-checks.md](security-checks.md) has the trial update, which tries one
on the Linux build machine, and the other checks.

## Steps

```sh
# 1. Find the new stable version.
curl -s 'https://chromiumdash.appspot.com/fetch_releases?channel=Stable&platform=Mac&num=1'

# 2. Move the checkout. This reverts patches, fetches the tag, syncs DEPS,
#    re-applies patches with a 3-way merge, and updates config/chromium_version.
tools/compass update-chromium 157.0.XXXX.YY
```

If patches fail:

```sh
# Conflicts are left in src/ as merge markers. Fix them, then:
tools/compass patches export
tools/compass patches status     # everything should say "applied"
```

Then:

1. Fix any **orphaned overrides** that `update-chromium` reports. An upstream
   file was renamed or deleted, and the override is being ignored.
2. Run `tools/compass gen debug` and fix GN arguments Chromium removed.
3. Run `tools/compass build`, then `tools/compass test`.
4. Run `tools/compass patches tests --run`: the tests that
   `patches/tests.json` names for each patch and override. A patch can
   apply cleanly and still stop working (the hook moved, the function it
   wraps is no longer called), and these tests catch that.
5. Go through `tools/compass patches tests --manual`, the checks only a
   person can do (DRM, installers, window frames, Android UI), and do a
   smoke test: sidebar, spaces, window sync, PiP, the top extensions.
6. Commit `config/chromium_version`, `patches/` and any code fixes as one
   commit: `Update Chromium to <version>`.

## Keeping updates cheap

- Every patch is a liability. When you touch one during an update, ask
  whether it could be an override or a hook into `//compass` instead.
- Watch upstream features we build on (vertical tab strip region, split tabs,
  auto-PiP). When they change, fix our code rather than patching theirs back.
- Major version updates are best done in a branch with CI building all three
  platforms before merge.

## The release alarm

`tools/chrome_release_alarm.py` compares the Chromium version of each
released Compass (`releases.json`, per channel and platform) with Chrome's
stable releases, and says when one lacks security fixes: 3 days after the
first such Chrome release (`--days`), or at once when a missing fix is for a
bug known to be exploited (the Chrome Releases blog or CISA's KEV catalog).
Run it with no arguments to see where we stand; it only prints.

`.github/workflows/chrome-release-alarm.yml` runs it every hour and posts to
the Discord webhook in the repository secret `CHROME_ALARM_WEBHOOK`. It
repeats itself only for a new Chrome version, a new channel or platform past
the limit, a newly exploited bug, and once a day. What it last sent is kept
in the Actions cache; losing it costs one extra message. A run that fails
means a feed couldn't be read or changed its format: fix the script, since
nothing else says that Compass is up to date.

It doesn't cover Linux and Android (not in `releases.json`) or iOS (the
system's WebKit). It compares version numbers, so it can't see a fix that
Chrome put in an older milestone after our newer one was cut.
