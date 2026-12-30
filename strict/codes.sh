#!/bin/bash
# Error codes: on every line of strict/tests/cxx that Safe C++ and ftlc --strict both refuse, a code of ours is one of
# Safe C++'s. A line where they differ has to be in strict/baseline/codes.txt; --update writes that file.
# Usage: SAFECXX=path/to/safec++ strict/codes.sh [--update]            (after strict/build.sh)
top=$(cd "$(dirname "$0")/.." && pwd)
export SX=${SAFECXX:-$(command -v safec++)}
[ -x "$SX" ] || { echo "codes: no Safe C++ compiler; set SAFECXX"; exit 2; }
D=$top/build/codes-check; rm -rf "$D"; mkdir -p "$D/ref" "$D/our"; export D; cd "$top/strict/tests/cxx" || exit 2
ls *.cpp | xargs -P 4 -I{} sh -c 'perl -e "alarm 40; exec @ARGV" "$SX" -std=c++20 -ferror-limit=0 -c {} -o /dev/null 2>&1 | grep -E "^{}:[0-9]+:[0-9]+: error" > "$D/ref/{}"' &
podman run --rm --network none -e FTLC_NOCACHE=1 -v "$top:/w" -w /w/strict/tests/cxx ftlc-llvm bash -c \
  'ls *.cpp | xargs -P 4 -I{} sh -c "timeout 40 /w/build/ftlc --strict -std=c++20 -ferror-limit=0 -isystem sys -include ../../include/safec.h -fsyntax-only {} 2>&1 | grep -E \"^{}:[0-9]+:[0-9]+: error\" > /w/build/codes-check/our/{}"' &
wait
list() { grep -hoE '^[^:]+:[0-9]+:|\[SCX[0-9]{4}\]$' "$1"/* | awk -v who="$2" '/^\[/{print who, at, $0; next}{at=$0}' | sort -u; }
{ list "$D/ref" ref; list "$D/our" our; } | awk '
  $1=="ref" { ref[$2] = ref[$2] $3 } $1=="our" { our[$2] = our[$2] $3 }
  END { for (l in our) if (l in ref) { n = split(our[l], c, /\]/); hit = 0
          for (i = 1; i < n; ++i) if (index(ref[l], c[i] "]")) hit = 1
          both++; if (!hit) print l, our[l], "Safe C++:", ref[l] }
        print both+0 > "/dev/stderr" }' 2>"$D/both" | sort > "$D/differ"
both=$(cat "$D/both"); known=$top/strict/baseline/codes.txt
[ "$both" -gt 500 ] || { echo "codes: FAIL, only $both lines compared"; exit 1; }
[ "${1:-}" = --update ] && cp "$D/differ" "$known"
new=$(comm -23 "$D/differ" <(sort "$known"))
echo "codes: $both lines both refuse, $(wc -l < "$D/differ" | tr -d ' ') with another code, $(printf %s "$new" | grep -c .) not listed"
[ -z "$new" ] || { printf '%s\n' "$new"; exit 1; }
