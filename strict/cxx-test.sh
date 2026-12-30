#!/bin/bash
# Checks the C++ rules on programs that use the built-in standard library
# (strict/tests/cxx/*.cpp): a line whose comment says 'refused' must get an
# error, and no other line may. 'accepted' marks correct code, for the count.
# A first line '// -std=c++23' names another version than C++20.
# Usage: strict/cxx-test.sh        (after strict/build.sh)
set -u
top=$(cd "$(dirname "$0")/.." && pwd)
podman run --rm --network none -v "$top:/w" -w /w -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
bad=0 lines=0 good=0
for f in strict/tests/cxx/*.cpp; do
  want=$(grep -n "// refused" "$f" | cut -d: -f1 | sort)
  std=$(sed -n "1s|^// \(-std=[a-z0-9+]*\).*|\1|p" "$f") std=${std:--std=c++20}
  out=$(build/ftlc $std -ferror-limit=0 --strict -fsyntax-only -I strict/include -isystem strict/tests/cxx/sys -fapinotes -include strict/include/safec.h "$f" 2>&1)
  rc=$?
  # An ordinary mistake in a case would pass for a refusal; a file about such mistakes says so at its top.
  head -3 "$f" | grep -q "^// not valid C++" || build/ftlc $std -ferror-limit=0 -fsyntax-only -isystem strict/tests/cxx/sys -fapinotes -include strict/include/safec.h "$f" >/dev/null 2>&1 || { echo "$f: does not compile without --strict"; bad=1; }
  # A crash would otherwise look like a file with nothing to refuse.
  [ $rc -le 1 ] || { echo "$f: the compiler died with $rc"; bad=1; }
  got=$(echo "$out" | grep -o "^[^ ]*$(basename "$f"):[0-9]*:[0-9]*: error" | sed "s/.*\.cpp:\([0-9]*\):.*/\1/" | sort -u)
  lines=$((lines + $(grep -c "// refused" "$f"))) good=$((good + $(grep -c "// accepted" "$f")))
  for l in $(comm -23 <(echo "$want") <(echo "$got")); do echo "$f:$l: accepted, must be refused"; bad=1; done
  for l in $(comm -13 <(echo "$want") <(echo "$got")); do echo "$f:$l: refused, must be accepted"; bad=1; done
done
# API notes: a key or value that means nothing here is an error at its line.
n=noted_wrong/APINotes.apinotes
echo "#include <noted_wrong/lib.h>" > /tmp/wrong.cpp
want=$(grep -n "# refused" strict/tests/cxx/sys/$n | cut -d: -f1 | sort)
got=$(build/ftlc -std=c++20 -ferror-limit=0 --strict -fsyntax-only -isystem strict/tests/cxx/sys -fapinotes -include strict/include/safec.h /tmp/wrong.cpp 2>&1 | grep -o "$n:[0-9]*" | sed "s/.*://" | sort -u)
[ -n "$want" ] && [ "$want" = "$got" ] || { echo "$n: errors expected at lines" $want", found at" $got; bad=1; }
# What a borrow error shows.
m=strict/tests/cxx/messages/borrow
build/ftlc -std=c++20 -ferror-limit=0 --strict -fsyntax-only $m.cpp 2>&1 | diff $m.txt - || { echo "$m.cpp: the messages changed"; bad=1; }
# Indexes are left to checks made as the program runs, so those have to be in the build.
checks=$(grep -c "^        case .*: return" strict/tests/cxx/checked-access.cpp) set=
if build/ftlc -std=c++20 --strict -I strict/include -isystem strict/tests/cxx/sys -fapinotes -include strict/include/safec.h strict/tests/cxx/checked-access.cpp -o /tmp/checked >/dev/null 2>&1 && [ "$(/tmp/checked)" = "read 0" ]; then
  for ((n = 1; n <= checks; ++n)); do
    set="$set x"
    /tmp/checked $set 2>&1 | grep -q "index out of range" || { echo "checked-access.cpp: case $n read out of range"; bad=1; }
  done
else echo "checked-access.cpp: does not build and run"; bad=1; fi
[ $checks -gt 0 ] && [ $lines -gt 0 ] && [ $good -gt 0 ] || { echo "no cases found"; exit 1; }
[ $bad = 0 ] && echo "ok: $lines refused lines, $good accepted lines, $checks run-time checks"
exit $bad'
