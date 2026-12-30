#!/bin/bash
# Checks the control-flow graph the front end hands to analyses: runs every
# strict/tests/flow/* through --flow-dump in one container and compares with NAME.expect.
# These files are what the graph promises; read a changed one against its source before accepting it.
# Usage: strict/flow-test.sh [--update]     (build first: strict/build.sh)
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
exec podman run --rm --network none -e FTLC_NOCACHE=1 -v "$top:/w" -w /w/strict/tests/flow ftlc-llvm bash -c '
n=0; bad=0; fns=0
for f in *.c *.cpp; do
  n=$((n+1))
  # The annotations are tokens only under --strict, whose own errors are not what is tested.
  strict=; case $f in strict-*) strict="--strict -I ../../include -include ../../include/safec.h" ;; esac
  /w/build/ftlc --flow-dump $strict -fsyntax-only -w $f >/tmp/got 2>/tmp/err
  echo "exit $?" >>/tmp/got
  fns=$((fns + $(grep -c "^function" /tmp/got)))
  if [ "$1" = --update ]; then cp /tmp/got $f.expect; continue; fi
  diff -u $f.expect /tmp/got || { bad=$((bad+1)); cat /tmp/err; echo "FAIL $f"; }
done
echo "$((n-bad)) of $n flow tests pass ($fns functions)"
[ $fns -gt 0 ] && [ $bad = 0 ]' _ "${1:-}"
