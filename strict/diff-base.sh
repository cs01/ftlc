#!/bin/bash
# Compares every error of two compilers, message and position, over a tree of C
# files: build/ftlc-base (kept from before a change) against build/ftlc.
# For a change that must alter no verdict. Prints the first differences and a count.
# LIMIT is the seconds each compiler gets for a file (20).
# Usage: strict/diff-base.sh [DIR] [NAME-GLOB] [extra ftlc flags...]
set -u
top=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-${SAFE_C_SRC:-$HOME/git/safe-c}/clang/test}
glob=${2:-*.c}
shift; shift
[ -x "$top/build/ftlc-base" ] || { echo "no build/ftlc-base: copy build/ftlc there before the change"; exit 2; }
# A run that never starts must not count the last one's results.
rm -rf "$top/build/diff" "$top/build/diff.log"; mkdir -p "$top/build/diff"
podman run --rm --network none -v "$top:/w" -v "$dir:/t:ro" -w /w -e FTLC_NOCACHE=1 -e LIMIT="${LIMIT-20}" ftlc-llvm bash -c '
glob=$1; shift
one() {
  f=$1; shift
  tag=$(echo "$f" | tr / _)
  for w in ftlc-base ftlc; do
    timeout ${LIMIT:-20} build/$w --strict -ferror-limit=0 -fsyntax-only -I strict/include -include strict/include/safec.h "$@" "$f" >/tmp/$tag.$w 2>&1
    echo "exit $?" >>/tmp/$tag.$w
  done
  errors=$(grep -c ": error:" /tmp/$tag.ftlc-base)
  # What a stopped compiler had printed so far says nothing about the rest, so such a file is counted apart.
  if grep -qx "exit 124" /tmp/$tag.ftlc-base /tmp/$tag.ftlc; then
    echo "stopped $errors $f $(tail -qn1 /tmp/$tag.ftlc-base /tmp/$tag.ftlc | tr "\n" " ")"
  elif cmp -s /tmp/$tag.ftlc-base /tmp/$tag.ftlc; then echo "same $errors"; else
    echo "differs $errors $f"
    { echo "=== $f"; diff /tmp/$tag.ftlc-base /tmp/$tag.ftlc; } >build/diff/$tag
  fi
  rm -f /tmp/$tag.*
}
export -f one
find -L /t -name "$glob" -type f | sort | xargs -P 8 -I{} bash -c "one \"\$@\"" _ {} "$@"' _ "$glob" "$@" >"$top/build/diff.log"
[ -s "$top/build/diff.log" ] || { echo "nothing was compared"; exit 2; }
cat "$top"/build/diff/* 2>/dev/null | head -${SHOW:-60}
awk '{n++; e+=$2} $1=="differs"{d++} $1=="stopped"{s++; print "not compared, over the time limit:", $3, $4, $5, $6, $7} END{printf "%d files, %d errors, %d files differ, %d not compared\n", n, e, d, s; exit !(n>0 && d+s==0)}' "$top/build/diff.log"
