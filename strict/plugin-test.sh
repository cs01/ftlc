#!/bin/bash
# Checks that a plugin with 'analyze' and 'flags' runs on every function, only when
# its flag is given, and that its errors count.
# Usage: strict/plugin-test.sh     (after strict/build-plugins.sh)
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
exec podman run --rm --network none -v "$top:/w:ro" -w /w ftlc-llvm bash -c '
f=strict/tests/plugins/locks.c; bad=0; p="build/ftlc-plugins -c -o /tmp/o.o"
want=$(grep -n "// refused" $f | cut -d: -f1)
# First without the flag, with the cache on: the flag must not get that answer back.
$p $f || { echo "FAIL: ran without its flag"; bad=1; }
for i in 1 2; do
  if $p --check-locks $f >/tmp/out 2>&1; then echo "FAIL: accepted"; bad=1; fi
  got=$(grep -oE "^[^ ]*locks.c:[0-9]+:[0-9]+: error" /tmp/out | cut -d: -f2 | sort -nu)
  [ "$want" = "$got" ] || { echo "FAIL: want lines" $want "got" $got; bad=1; }
done
u=strict/tests/plugins/unsettled.c
restless=$(grep -n "// refused" $u | cut -d: -f1)
$p --check-unsettled $u >/tmp/out 2>&1 || true
got=$(grep -oE "^[^ ]*unsettled.c:[0-9]+:[0-9]+: error" /tmp/out | cut -d: -f2 | sort -nu)
[ -n "$restless" ] && [ "$restless" = "$got" ] || { echo "FAIL: want lines" $restless "of $u got" $got; bad=1; }
if build/ftlc -c -o /tmp/o.o --check-locks $f 2>/dev/null; then echo "FAIL: a compiler without the plugin took its flag"; bad=1; fi
[ -n "$want" ] && [ $bad = 0 ] && echo "ok: plugin errors on" $(echo "$want" | wc -l) "lines"'
