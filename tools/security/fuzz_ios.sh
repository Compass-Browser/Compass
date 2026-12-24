#!/bin/bash
# Copyright 2026 The Compass Authors
# Use of this source code is governed by a BSD-style license that can be
# found in the LICENSE file.
#
# Fuzzes the iOS app's readers of what others send, on a Mac: ios/Fuzz with
# libFuzzer and AddressSanitizer (docs/security-checks.md).
#
#   tools/security/fuzz_ios.sh <private folder> [seconds] [target...]
#
# Targets: boost invite extension easel room (default: all, 4 at a time).
# Inputs that break something, logs and the corpus go to the private folder
# and never into a repository: this one is public. Exits 1 if there are any
# such inputs, 2 if it couldn't run.
set -euo pipefail

fail() { echo "fuzz_ios: $*" >&2; exit 2; }

[ $# -ge 1 ] || fail "usage: fuzz_ios.sh <private folder> [seconds] [target...]"
[ "$(uname)" = Darwin ] || fail "needs a Mac with Xcode"
umask 077
# Before making it: the nearest folder there is.
parent="$1"
while [ ! -d "$parent" ]; do parent="$(dirname "$parent")"; done
if git -C "$parent" rev-parse --git-dir >/dev/null 2>&1; then
  fail "$1 is in a git repository; findings must stay out of one"
fi
mkdir -p "$1"
OUT="$(cd "$1" && pwd -P)"
SECONDS_EACH="${2:-60}"
[[ "$SECONDS_EACH" =~ ^[1-9][0-9]*$ ]] || fail "seconds must be a number: $SECONDS_EACH"
shift; [ $# -eq 0 ] || shift
ALL="boost invite extension easel room"
TARGETS="${*:-$ALL}"
for target in $TARGETS; do
  case " $ALL " in *" $target "*) ;; *) fail "no target \"$target\" (one of: $ALL)" ;; esac
done
# Xcode comes without libFuzzer.
LIB="${COMPASS_LIBFUZZER:-}"
if [ -z "$LIB" ]; then
  for llvm in /opt/homebrew/opt/llvm /usr/local/opt/llvm; do
    for lib in "$llvm"/lib/clang/*/lib/darwin/libclang_rt.fuzzer_no_main_osx.a; do
      [ ! -f "$lib" ] || LIB="$lib"
    done
  done
fi
[ -f "$LIB" ] || fail "no libFuzzer: brew install llvm, or set COMPASS_LIBFUZZER"
export COMPASS_LIBFUZZER="$LIB"

IOS="$(cd "$(dirname "$0")/../../ios" && pwd -P)"
"$IOS/scripts/fetch_boringssl.sh"
BUILD=(swift build --package-path "$IOS/Fuzz" --scratch-path "$IOS/build/fuzz"
  -c release -j "${COMPASS_JOBS:-6}" --sanitize address
  -Xswiftc -sanitize-coverage=edge,trace-cmp,inline-8bit-counters,pc-table
  # The targets reach the package's internals.
  -Xswiftc -enable-testing)
nice "${BUILD[@]}" >"$OUT/build.log" 2>&1 || { grep -a "error:" "$OUT/build.log" | cut -c1-300 | head >&2 || true; fail "the build failed: $OUT/build.log"; }
PROGRAM="$("${BUILD[@]}" --show-bin-path 2>/dev/null)/CompassFuzz"

TEMP="$(mktemp -d)"
trap 'rm -rf "$TEMP"' EXIT
COMPASS_FUZZ_WRITE_SEEDS="$TEMP/seeds" "$PROGRAM"

# Swift stops with SIGTRAP, which only AddressSanitizer can hand to libFuzzer.
export ASAN_OPTIONS=handle_sigtrap=1:detect_leaks=0:abort_on_error=0:symbolize=1

fuzz() {
  local target="$1" dictionary=()
  mkdir -p "$OUT/$target/corpus" "$OUT/$target/findings" "$TEMP/$target"
  case "$target" in
    boost | invite) dictionary=(-dict="$IOS/Fuzz/Dictionaries/links.dict") ;;
    extension) dictionary=(-dict="$IOS/Fuzz/Dictionaries/extension.dict") ;;
  esac
  # -fork: a finding doesn't end the run, so one can't hide the others.
  COMPASS_FUZZ_TARGET="$target" TMPDIR="$TEMP/$target" nice "$PROGRAM" \
    -fork=1 -ignore_crashes=1 -ignore_ooms=1 -ignore_timeouts=1 \
    -max_total_time="$SECONDS_EACH" -timeout=10 -rss_limit_mb=1024 -malloc_limit_mb=512 \
    -max_len=65536 ${dictionary[@]+"${dictionary[@]}"} \
    -artifact_prefix="$OUT/$target/findings/" \
    "$OUT/$target/corpus" "$TEMP/seeds/$target" >"$OUT/$target/log.txt" 2>&1 || true

  # Many inputs, few causes: where the 30 smallest stop, with a count.
  local file
  while IFS= read -r file; do
    { COMPASS_FUZZ_TARGET="$target" TMPDIR="$TEMP/$target" "$PROGRAM" -timeout=10 -rss_limit_mb=1024 \
      -malloc_limit_mb=512 "$file" 2>&1 || true; } |
      { grep -aE 'Rule broken|libFuzzer: |^ +#[0-9]+ .*\.swift:[0-9]' || true; } |
      sed -E 's/^.*(Rule broken)/\1/; s/^==[0-9]+== ?//; s/^ +#[0-9]+ 0x[0-9a-f]+ in //; s/ \(CompassFuzz.*//' |
      head -3 | tr '\n' '|'
    echo
  done < <(find "$OUT/$target/findings" -type f -size -65k -exec ls -Sr {} + 2>/dev/null | head -30) |
    sort | uniq -c | sort -rn >"$OUT/$target/causes.txt"
}
export -f fuzz
export OUT TEMP IOS PROGRAM SECONDS_EACH
printf '%s\n' $TARGETS | xargs -n 1 -P 4 bash -c 'fuzz "$1"' _

status=0
for target in $TARGETS; do
  progress="$(grep -aE '^#[0-9]+: cov:' "$OUT/$target/log.txt" | tail -1 || true)"
  [ -n "$progress" ] || { echo "$target: didn't run; see $OUT/$target/log.txt"; status=2; continue; }
  found="$(find "$OUT/$target/findings" -type f | wc -l | tr -d ' ')"
  causes="$(wc -l <"$OUT/$target/causes.txt" | tr -d ' ')"
  echo "$target: $progress; inputs that break it: $found, places: $causes (causes.txt)"
  [ "$found" -eq 0 ] || [ "$status" -eq 2 ] || status=1
done
[ "$status" -ne 1 ] || echo "Try one again: COMPASS_FUZZ_TARGET=<target> ASAN_OPTIONS=handle_sigtrap=1 $PROGRAM <file in $OUT/<target>/findings>"
exit "$status"
