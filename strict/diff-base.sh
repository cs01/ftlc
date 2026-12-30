#!/bin/bash
# Compares every error of two compilers, message and position, over a tree of C
# files: build/ftlc-base (kept from before a change) against build/ftlc.
# For a change that must alter no verdict. Prints the first differences and a count.
# Usage: strict/diff-base.sh [DIR] [NAME-GLOB] [extra ftlc flags...]
set -u
top=$(cd "$(dirname "$0")/.." && pwd)
dir=${1:-$HOME/git/safe-c-release-0.5.26/src/clang/test}
glob=${2:-*.c}
shift; shift
[ -x "$top/build/ftlc-base" ] || { echo "no build/ftlc-base: copy build/ftlc there before the change"; exit 2; }
rm -rf "$top/build/diff"; mkdir -p "$top/build/diff"
podman run --rm --network none -v "$top:/w" -v "$dir:/t:ro" -w /w -e FTLC_NOCACHE=1 -e OWN_ALWAYS="${OWN_ALWAYS-}" ftlc-llvm bash -c '
[ -n "$OWN_ALWAYS" ] || unset OWN_ALWAYS
glob=$1; shift
one() {
  f=$1; shift
  tag=$(echo "$f" | tr / _)
  for w in ftlc-base ftlc; do
    timeout 20 build/$w --strict -ferror-limit=0 -fsyntax-only -I strict/include -include strict/include/safec.h "$@" "$f" >/tmp/$tag.$w 2>&1
    echo "exit $?" >>/tmp/$tag.$w
  done
  errors=$(grep -c ": error:" /tmp/$tag.ftlc-base)
  if cmp -s /tmp/$tag.ftlc-base /tmp/$tag.ftlc; then echo "same $errors"; else
    echo "differs $errors $f"
    { echo "=== $f"; diff /tmp/$tag.ftlc-base /tmp/$tag.ftlc; } >build/diff/$tag
  fi
  rm -f /tmp/$tag.*
}
export -f one
find -L /t -name "$glob" -type f | sort | xargs -P 8 -I{} bash -c "one \"\$@\"" _ {} "$@" >build/diff.log' _ "$glob" "$@"
cat "$top"/build/diff/* 2>/dev/null | head -${SHOW:-60}
awk '{n++; e+=$2} $1=="differs"{d++} END{printf "%d files, %d errors, %d files differ\n", n, e, d; exit !(n>0 && d==0)}' "$top/build/diff.log"
