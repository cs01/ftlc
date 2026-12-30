#!/bin/bash
# Compares verdicts per line with Safe C++ on every .cpp file of a directory, and prints the lines that
# --strict accepts and safec++ refuses. There must be none: --strict may refuse more, never less.
# Write one case to a line, so that both compilers put their error on it.
# A first line '// -std=c++23' names another version than C++20.
# Usage: strict/cxx-diff.sh DIR [--both]     (--both: also what only --strict refuses, marked 'stricter')
# SAFECXX names the reference compiler.
set -u
top=$(cd "$(dirname "$0")/.." && pwd)
dir=$(cd "$1" && pwd) || exit 2
both=${2:-}
safecxx=${SAFECXX:-/private/tmp/claude-501/s/382439318764/scratchpad/sc/pkg/safe-c-macos-arm64/bin/safec++}
[ -x "$safecxx" ] || { echo "no reference compiler at $safecxx"; exit 2; }
out=$(mktemp -d) || exit 2
trap 'rm -rf "$out"' EXIT
export safecxx top out
# The annotations are macros of safec.h for ftlc, and words of the language for safec++.
printf '%s\0' "$dir"/*.cpp | xargs -0 -n 1 -P 6 bash -c 'b=$(basename "$1" .cpp); std=$(sed -n "1s|^// \(-std=[a-z0-9+]*\).*|\1|p" "$1"); "$safecxx" ${std:--std=c++20} -isystem "$top/strict/tests/cxx/sys" -ferror-limit=0 -c "$1" -o /dev/null >"$out/$b.safe" 2>&1; echo $? >"$out/$b.safe.rc"' _
podman run --rm --network none -v "$top:/w" -v "$dir:/cases:ro" -w /w -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
for f in /cases/*.cpp; do
  echo "@@$(basename "$f" .cpp)"
  std=$(sed -n "1s|^// \(-std=[a-z0-9+]*\).*|\1|p" "$f") std=${std:--std=c++20}
  build/ftlc --strict $std -ferror-limit=0 -fsyntax-only -I strict/include -isystem strict/tests/cxx/sys -include strict/include/safec.h "$f" 2>&1
  rc=$?; [ $rc -le 1 ] || echo "@died $rc"
  build/ftlc $std -ferror-limit=0 -fsyntax-only -isystem strict/tests/cxx/sys -include strict/include/safec.h "$f" 2>&1 | grep ": error" | sed "s/^/@plain /"
done' >"$out/ours"
bad=0 cases=0 refused=0
for f in "$dir"/*.cpp; do
  head -3 "$f" | grep -q "^// not valid C++" && continue
  b=$(basename "$f" .cpp)
  [ "$(cat "$out/$b.safe.rc")" -le 1 ] || { echo "$b: safec++ died"; bad=1; }
  ours=$(sed -n "/^@@$b\$/,/^@@/p" "$out/ours")
  # A case that is not C++ would pass for a refusal.
  echo "$ours" | grep -E '^@(plain|died)' && bad=1
  grep -o "$b.cpp:[0-9]*:[0-9]*: error: .*" "$out/$b.safe" | grep -v '\[SCX' | sed 's/^/not a Safe C++ rule: /'
  grep -o "$b.cpp:[0-9]*:[0-9]*: \(fatal \)\?error" "$out/$b.safe" | cut -d: -f2 | sort -u >"$out/safe"
  echo "$ours" | grep -v '^@plain' | grep -o "$b.cpp:[0-9]*:[0-9]*: error" | cut -d: -f2 | sort -u >"$out/ftlc"
  cases=$((cases + $(grep -c '^[^/#].*[({]' "$f"))) refused=$((refused + $(wc -l <"$out/safe")))
  for l in $(comm -23 "$out/safe" "$out/ftlc"); do
    bad=1
    echo "LAXER $b.cpp:$l: $(sed -n "${l}p" "$f")"
    grep "$b.cpp:$l:[0-9]*: error" "$out/$b.safe" | head -1 | sed 's/.*error: /        /'
  done
  [ "$both" = --both ] && for l in $(comm -13 "$out/safe" "$out/ftlc"); do
    echo "stricter $b.cpp:$l: $(sed -n "${l}p" "$f")"
    echo "$ours" | grep "$b.cpp:$l:[0-9]*: error" | head -1 | sed 's/.*error: /        /'
  done
done
echo "$cases cases, $refused lines refused by Safe C++"
exit $bad
