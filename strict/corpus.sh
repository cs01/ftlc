#!/bin/bash
# Never laxer, on whole programs: every C program of Safe C's own corpora (clang/utils/safe-c), judged by Safe C's
# driver and by ftlc --strict, in both bounds modes. A program Safe C refuses and --strict accepts is a bug: each is
# printed with Safe C's message, and any that strict/baseline/corpus.txt does not list with a reason makes this fail.
# So does a program only --strict refuses, or one a missing header kept from being compared, unless it is listed.
# strict/corpus.ts compares; build/corpus/{runtime,proven}/{sc,ours} keep what each compiler said.
# Usage: SAFECC=path/to/safecc strict/corpus.sh [--lines]      (after strict/build.sh)
#        --lines prints every refused line that --strict does not report
top=$(cd "$(dirname "$0")/.." && pwd)
export R=${SAFE_C_SRC:-$HOME/git/safe-c} D=$top/build/corpus CC=${SAFECC:-safecc}
export S=$R/clang/utils/safe-c
CC=$(command -v "$CC") || { echo "no Safe C compiler: set SAFECC"; exit 1; }
cd "$S" || exit 1
# What the last run said must not stand in for this one.
rm -rf "$D"; mkdir -p "$D"/{runtime,proven}/{sc,ours} "$D/std"
# Safe C's own library headers, but with this tree's safec.h; a program may name them by their place in the tree.
cp "$R"/safe-c-std/*.h "$D/std"; rm -f "$D/std/safec.h"
# Each line: a program, then the flags its corpus's own check.sh gives it. holes/check.sh defines away old annotations.
old='-D_Taken_if_true= -D_Taken_if_zero= -D_Exclusive= -D_View= -D_Unchecked= -D_Returns_owned= -D_Lifetimebound= -D_Unsynchronized= -D_Takes(N)='
find everyday holes cve races pools smoke errors errors-fixed -name '*.c' | sort | while read -r f; do
  own=; case $f in
    holes/link/*) own='-I holes/link/common' ;;
    holes/nolink/*) own=$(sed -n 's,^//FLAGS:,,p' "$f") ;;
    holes/blind*) ;;
    holes/*/*) own=$old ;;
  esac
  echo "$f -std=gnu17 $own -I $(dirname "$f")"  # no blank at the end: xargs -L would join the next line
done > "$D/files"
for mode in runtime proven; do sed "s/^/$mode /" "$D/files"; done > "$D/jobs"
export SDKROOT=$(xcrun --show-sdk-path)
one() {
  m=$1 f=$2; shift 2; out=$D/$m/sc/${f//\//_}
  perl -e 'alarm 40; exec @ARGV' "$CC" -fsafe-c-bounds=$m -fsyntax-only -ferror-limit=0 -w "$@" -I "$R/safe-c-std" "$f" > "$out" 2>&1
  echo "exit $?" >> "$out"
}
export CC; export -f one
xargs -P 4 -L 1 bash -c 'one "$@"' _ < "$D/jobs" &
podman run --rm -i --network none -v "$R:/s:ro" -v "$D/std:/s/safe-c-std:ro" -v "$top:/w" -w /s/clang/utils/safe-c -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
  one() {
    m=$1 f=$2; shift 2; out=/w/build/corpus/$m/ours/${f//\//_}
    timeout 30 /w/build/ftlc --strict --strict-bounds=$m -fsyntax-only -ferror-limit=0 -w -I /w/strict/include "$@" -I /w/build/corpus/std -isystem /w/strict/include/mac "$f" > "$out" 2>&1
    echo "exit $?" >> "$out"
  }
  export -f one; xargs -P 4 -L 1 bash -c "one \"\$@\"" _' < "$D/jobs"
wait
exec bun "$top/strict/corpus.ts" "$@"
