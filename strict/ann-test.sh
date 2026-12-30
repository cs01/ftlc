#!/bin/bash
# Checks what --strict records for each annotation: runs every strict/tests/ann/*.c
# through --strict-dump in one container and compares with NAME.c.expect.
# Usage: strict/ann-test.sh [--update]     (build first: strict/build.sh)
set -eu
top=$(cd "$(dirname "$0")/.." && pwd)
exec podman run --rm --network none -e FTLC_NOCACHE=1 -v "$top:/w" -w /w/strict/tests/ann ftlc-llvm bash -c '
n=0; bad=0
for f in *.c; do
  n=$((n+1))
  # Errors as "LINE: error: text": the drawn snippet is not what is tested.
  /w/build/ftlc --strict-dump -fsyntax-only -I ../../include -include ../../include/safec.h --diagnostics-format=json $f >/tmp/out 2>/tmp/err
  rc=$?
  { cat /tmp/out; sed -n "s/^{\"kind\":\"[^\"]*\",\"severity\":\"error\",\"file\":\"[^\"]*\",\"line\":\([0-9]*\),\"col\":[0-9]*,\"message\":\"\([^\"]*\)\".*/\1: error: \2/p" /tmp/err; echo "exit $rc"; } >/tmp/got
  if [ "$1" = --update ]; then cp /tmp/got $f.expect; continue; fi
  diff -u $f.expect /tmp/got || { bad=$((bad+1)); echo "FAIL $f"; }
done
echo "$((n-bad)) of $n annotation tests pass"
[ $n -gt 0 ] && [ $bad = 0 ]' _ "${1:-}"
