#!/bin/bash
# An enum can hold a number that no case names. A function whose switch returns for every name stops there
# instead of returning whatever was in the register, in C and in C++.
# Usage: strict/end-test.sh        (after strict/build.sh)
top=$(cd "$(dirname "$0")/.." && pwd)
podman run --rm --network none -v "$top:/w:ro" -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
cd /tmp; bad=0 n=0
echo "enum E { A, B }; int f(enum E e) { switch (e) { case A: return 1; case B: return 2; } } int main(int c, char **v) { (void)v; return f((enum E)(c > 1 ? 7 : 1)); }" | tee a.c > a.cpp
for f in a.c a.cpp; do for o in -O0 -O2; do
  n=$((n + 1))
  /w/build/ftlc --strict $o -include /w/strict/include/safec.h $f -o a 2>err || { echo "$f $o: does not build: $(grep -m1 error: err)"; bad=1; continue; }
  ./a; [ $? = 2 ] || { echo "$f $o: a named value gives the wrong result"; bad=1; }
  ./a x 2>&1 | grep -q "ended without returning a value" || { echo "$f $o: an unnamed value does not stop the program"; bad=1; }
done; done
[ $bad = 0 ] && echo "ok: $n programs stop at the end of a function"'
