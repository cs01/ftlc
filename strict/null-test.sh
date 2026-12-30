#!/bin/bash
# Checks the null rules on strict/tests/null/*.c: a line whose comment says
# 'refused' must get an error, and no other line may.
# Usage: strict/null-test.sh        (after strict/build.sh)
set -u
top=$(cd "$(dirname "$0")/.." && pwd)
podman run --rm --network none -v "$top:/w" -w /w -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
bad=0 lines=0
for f in strict/tests/null/*.c; do
  want=$(grep -n "// refused" "$f" | cut -d: -f1 | sort)
  got=$(build/ftlc -ferror-limit=0 --strict --strict-bounds=runtime -fsyntax-only -I strict/include -include strict/include/safec.h "$f" 2>&1 |
        grep -o "^[^ ]*$(basename "$f"):[0-9]*:[0-9]*: error" | sed "s/.*\.c:\([0-9]*\):.*/\1/" | sort -u)
  lines=$((lines + $(echo "$want" | wc -l)))
  for l in $(comm -23 <(echo "$want") <(echo "$got")); do echo "$f:$l: accepted, must be refused"; bad=1; done
  for l in $(comm -13 <(echo "$want") <(echo "$got")); do echo "$f:$l: refused, must be accepted"; bad=1; done
done
[ $lines -gt 0 ] || { echo "no cases found"; exit 1; }
[ $bad = 0 ] && echo "ok: $lines refused lines"
exit $bad'
