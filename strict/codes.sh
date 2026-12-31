#!/bin/bash
# Error codes: on every line that the reference and ftlc --strict both refuse, a code of ours is one of the reference's.
# C++: strict/tests/cxx against Safe C++. C: our other tests and Safe C's own, against Safe C.
# A line where they differ has to be in strict/baseline/codes.txt; --update writes that file.
# Usage: SAFECXX=path/to/safec++ SAFECC=path/to/safecc SAFE_C_SRC=... strict/codes.sh [--update]     (after strict/build.sh)
top=$(cd "$(dirname "$0")/.." && pwd)
export SX=${SAFECXX:-$(command -v safec++)} SC=${SAFECC:-$(command -v safecc)} T=$top/strict/tests
[ -x "$SX" ] || { echo "codes: no Safe C++ compiler; set SAFECXX"; exit 2; }
[ -x "$SC" ] || { echo "codes: no Safe C compiler; set SAFECC"; exit 2; }
export D=$top/build/codes-check; rm -rf "$D"; mkdir -p "$D"/{cxx,c}-{ref,our}; cd "$T" || exit 2
export SDKROOT=$(xcrun --show-sdk-path)
# Errors in the file itself: one in a header has another file's line.
errors() { grep -E "^$1:[0-9]+:[0-9]+: error"; }
# As in cxx-test.sh, a first line '// -std=c++23' names another version.
version() { local v; v=$(sed -n '1s|^// \(-std=[a-z0-9+]*\).*|\1|p' "$1"); echo "${v:--std=c++20}"; }
ref() {
  local n=${1//\//_}
  case $1 in
    cxx/*) perl -e 'alarm 40; exec @ARGV' "$SX" $(version "$1") -ferror-limit=0 -c "$1" -o /dev/null 2>&1 | errors "$1" > "$D/cxx-ref/$n" ;;
    # In both bounds modes, since only an error-free file gets to the ownership rules.
    *) for m in proven runtime; do
         perl -e 'alarm 40; exec @ARGV' "$SC" -funsigned-char -fsafe-c-bounds=$m -fsyntax-only -ferror-limit=0 "$1" 2>&1
       done | errors "$1" | sort -u > "$D/c-ref/$n" ;;
  esac
}
export -f errors version ref
ls cxx/*.cpp */*.c > "$D/files"
xargs -P 4 -I{} bash -c 'ref {}' < "$D/files" &
podman run --rm -i --network none -e FTLC_NOCACHE=1 -v "$top:/w" -w /w/strict/tests ftlc-llvm bash -c '
  '"$(declare -f errors version)"'
  our() {
    local n=${1//\//_} o=/w/build/codes-check
    case $1 in
      cxx/*) timeout 40 /w/build/ftlc --strict $(version "$1") -ferror-limit=0 -isystem cxx/sys -include /w/strict/include/safec.h -fsyntax-only "$1" 2>&1 | errors "$1" > $o/cxx-our/$n ;;
      *) for m in proven runtime; do
           timeout 40 /w/build/ftlc --strict --strict-bounds=$m -ferror-limit=0 -fsyntax-only -include /w/strict/include/safec.h "$1" 2>&1
         done | errors "$1" | sort -u > $o/c-our/$n ;;
    esac
  }
  export -f errors version our; xargs -P 4 -I{} bash -c "our {}"' < "$D/files" &
wait
# Safe C's own tests: strict/lax-c.sh leaves what both compilers say about them.
bash "$top/strict/lax-c.sh" > "$D/lax" || { cat "$D/lax"; echo "codes: FAIL, strict/lax-c.sh found something first"; exit 1; }
for f in "$top"/build/lax/sc/*; do n=${f##*/}; cp "$f" "$D/c-ref/$n"; cat "$top"/build/lax/{proven,runtime}/"$n" > "$D/c-our/$n"; done
list() { grep -hoE '^[^:]+:[0-9]+:|\[SCX?[0-9]{4}\]$' "$1"/* | awk -v who="$2" '/^\[/{print who, at, $0; next}{at=$0}' | sort -u; }
# What two compilers say about the same lines: 'file:line: ours Name: theirs' where no code is shared, and the number of lines.
compare() {
  { list "$D/$1-ref" ref; list "$D/$1-our" our; } | awk -v name="$2" -v count="$D/$1-both" '
    $1=="ref" { ref[$2] = ref[$2] $3 } $1=="our" { our[$2] = our[$2] $3 }
    END { for (l in our) if (l in ref) { n = split(our[l], c, /\]/); hit = 0
            for (i = 1; i < n; ++i) if (index(ref[l], c[i] "]")) hit = 1
            both++; if (!hit) print l, our[l], name ":", ref[l] }
          print both+0 > count }'
}
{ compare cxx "Safe C++"; compare c "Safe C"; } | sed 's|^cxx/||; s|^[A-Za-z]*/\(safe-c-\)|\1|' | sort > "$D/differ"
known=$top/strict/baseline/codes.txt; bad=0
[ "${1:-}" = --update ] && cp "$D/differ" "$known"
new=$(comm -23 "$D/differ" <(sort "$known"))
for lang in "cxx C++ 500 \[SCX" "c C 1500 \[SC0"; do
  read -r id name least code <<< "$lang"; both=$(cat "$D/$id-both")
  [ "$both" -gt "$least" ] || { echo "codes: FAIL, only $both lines of $name compared"; bad=1; }
  echo "codes: $name: $both lines both refuse, $(grep -c "$code" "$D/differ") with another code, $(printf %s "$new" | grep -c "$code") not listed"
done
[ -z "$new" ] || { printf '%s\n' "$new"; bad=1; }
exit $bad
