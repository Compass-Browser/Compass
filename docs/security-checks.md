# Security checks

What looks for missing security updates and for mistakes in Compass's own
code, where each check runs, and who sees what it finds.

| Check | Runs | Result goes to |
| --- | --- | --- |
| Chrome release alarm | GitHub, hourly | private Discord webhook |
| Release reminder ([release-schedule.md](release-schedule.md)) | GitHub, daily | private Discord webhook |
| Trial update | Linux build machine | private folder |
| Dependencies: Dependabot | GitHub, weekly | alerts: admins; update PRs: public |
| Dependencies: `govulncheck` (`tools/server_vulnerabilities.py`) | GitHub, server changes and Mondays | public log |
| Dependencies: `dependency_pins.py` | GitHub, daily | public log, counts only |
| Risky patches | GitHub, every push and PR | public summary: category and file |
| Tests of fixed holes | with the other tests | as the other tests |
| Fuzzing | Linux build machine; iOS on a Mac | private folder |
| Memory errors (ASan) | Linux build machine | private folder |
| CodeQL | GitHub, Tuesdays | code scanning: write access |
| AI review | a developer's machine | private folder |
| Secret scanning, push protection | GitHub, every push | admins; the push is refused |

## Keep unfixed holes private

This repository is public. A hole nobody has fixed yet never goes into a
commit, an issue, a pull request or a CI log:

- Fuzzing, ASan, the trial update and the AI review run only on our own
  machines and write to a folder outside any git repository. They refuse a
  folder inside one. Set it with `COMPASS_FINDINGS_DIR` or the script's option.
- A test for a hole, or an input that crashes, comes with the fix or after it.
- Never attach a self-hosted runner to pull requests.

## Security updates

**Chrome release alarm** (`tools/chrome_release_alarm.py`): see
[rebasing.md](rebasing.md), "The release alarm".

**Trial update** (`tools/security/trial_update.py`): moves a checkout kept for
that to Chrome's newest stable, merges the patches, builds, and runs the unit
and browser tests. The result is a report and a local branch,
`trial/<version>`. It never pushes, publishes or exports patches: after a
conflict a person does.

```sh
touch <chromium dir>/.compass-trial-checkout   # once: nobody works here
python3 tools/security/trial_update.py run --dry-run
python3 tools/security/trial_update.py run     # again to go on after a stop
python3 tools/security/trial_update.py restore <version>
```

In a container the tests get a virtual screen (`xvfb` and `openbox` must be
installed) and run without Chromium's sandbox. Tests that lose their window's
focus to another test's fail in the first pass; the second runs them alone.

Restore the checkout before fuzzing in it. Exit codes: 0 fine, 1 problems, 2 it
couldn't run, 3 the checkout is in use.

**Dependencies.** `.github/dependabot.yml` covers Go, npm, Docker and
Actions, which are pinned by commit. `tools/dependency_pins.py` covers what's
pinned in our own scripts, Sparkle, BoringSSL, Bergamot and others, and
swift-protobuf, as Dependabot can't read the iOS package. Run it
locally for the details (`GITHUB_TOKEN=$(gh auth token)`, or GitHub's limit
stops it). It fails until a known hole is fixed, or is in its `REVIEWED` list
with the reason it doesn't concern us. A feed it can't read is an error, never
"none known".

## Our own code

**Risky patches** (`tools/risky_patches.py`): names the changed files that touch
the sandbox, IPC, permissions, CSP, navigation, network security or extensions'
privileges. A reminder for the reviewer; it never fails a change.

**Fuzzing.** `test/fuzz/` has the targets of the code that reads other people's
data: shared links, synced and room records, filter lists, update manifests,
live plugins, MCP messages. They run on Linux only: `compass_parser_fuzztests`
has the parsers that need no browser, `compass_fuzztests` the rest. For a new
target, add a `FUZZ_TEST` there and its name to the program's list in `BUILD.gn`.
State what must hold, not only that it doesn't crash: "a room never gives a tab
an address that isn't shareable".

```sh
tools/compass gen asan                 # once, on Linux
tools/compass build -c asan compass_parser_fuzztests compass_fuzztests \
    compass_unittests
python3 tools/security/nightly.py --findings ~/.compass-findings/nightly \
    --fuzz-for 20m --unit-tests
```

`--build` builds first, `--only LinksFuzzTest.InviteLink` runs one. Each test
goes on from the inputs earlier runs kept. Exit codes: 0 nothing found, 1
something found, 2 it couldn't run. To run an input that crashed again:

```sh
FUZZTEST_REPLAY=<input> out/Asan/<program> --fuzz=<test>
```

**Fuzzing on iOS.** `ios/Fuzz` compiles the app's own readers of shared Boosts,
room invites, extension packages, and easel and room records, for the Mac, with
libFuzzer and AddressSanitizer. It needs `brew install llvm`: Xcode comes without
libFuzzer.

```sh
tools/security/fuzz_ios.sh ~/.compass-findings/ios 600          # every target
tools/security/fuzz_ios.sh ~/.compass-findings/ios 600 invite   # one
```

`<target>/causes.txt` groups the inputs by where they stop. Exit codes: 0
nothing found, 1 something found, 2 it couldn't run.

**Memory errors.** The `asan` configuration (`config/args/asan.gn`) stops a test
at a use after free, an overflow or a failed DCHECK. `nightly.py --unit-tests`
runs `compass_unittests` with it.

**CodeQL** reads the Go, TypeScript, JavaScript, Python and workflow code. Not
C++ or Swift: those need a full build.

**AI review** (`tools/security/ai_review.py`): sends the changes since the last
review to the local `claude` command, which can only read files of that commit.
Run it before a beta. What it finds are suspicions that a person checks.

```sh
python3 tools/security/ai_review.py --start <commit>   # the first time
python3 tools/security/ai_review.py
```

Exit codes: 0 no findings, 1 incomplete, 2 refused, 10 findings.

**Tests of fixed holes** are ordinary tests, so they run with the others on
every platform: shared easel images are never pages, others' captures load only
once the user agrees, shared and pinned URLs never run scripts, Boost links and
update addresses can't claim more than they may, and an MCP client gets nothing
before the user answers. On the server every route needs a token unless
`publicRoutes` (`server/server/auth_routes_test.go`) lists it, and a new room
route has to be added to the table in `server/rooms/rooms_test.go`.
