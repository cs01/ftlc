#!/bin/bash
# Never laxer: the real Safe C compiler (driver mode, every rule on) against ftlc --strict with its defaults,
# error lines per file. A line counts as refused if the default run or a run with --strict-bounds=runtime refuses
# it: both compilers skip ownership while a file has other errors, and proven bounds finds more of those than Safe C's
# driver, which checks bounds at run time. A line Safe C refuses and --strict accepts is a bug: each is printed with Safe C's message,
# and any that strict/baseline/lax-c.txt does not list with a reason makes this fail.
# The same fault on another line is never matched here: it needs an entry in that file ('file.c:line reason').
# Usage: strict/lax-c.sh            (after strict/build.sh)
top=$(cd "$(dirname "$0")/.." && pwd)
export T=$HOME/git/safe-c-release-0.5.26/src/clang/test C=$HOME/git/safe-c-release-0.5.26/src/build/bin/clang D=$top/build/lax
rm -rf "$D"; mkdir -p "$D/sc" "$D/proven" "$D/runtime"; cd "$T" || exit 1
export SDKROOT=$(xcrun --show-sdk-path)
[ -x "$C" ] || { echo "no Safe C compiler at $C"; exit 1; }
# Safe C's own library headers, but with this tree's safec.h; and a mach/mach.h with nothing in it, so that a test
# which includes the Mac's is compared up to its end and the lines that use it name things nobody declared.
mkdir -p "$D/std" "$D/mac/mach"; cp ../../safe-c-std/*.h "$D/std"; rm -f "$D/std/safec.h"; echo '// empty' > "$D/mac/mach/mach.h"
# split-file tests hold several files in one; x86 assembly is an error of its own on an Arm Mac.
# Each line: a file, then the include flags. Mock library headers count as the C library only where the test says
# -isystem: Safe C trusts a declaration of memcpy in a system header and no other. The language is the test's, or
# Clang's default (ftlc's is C23, where two structs of one name can be one type). The last field is Safe C's alone:
# the machine a test with no headers is written for, whose sections and registers it names.
grep -L split-file Sema/safe-c-*.c Frontend/safe-c-*.c | grep -v x86-asm | while read f; do
  d=$(dirname "$f"); how=-I; grep -q -e '-isystem %S/Inputs' "$f" && how=-isystem
  std=; grep -q 'RUN:.*safe-c-std' "$f" && std="-iquote ../../safe-c-std"
  lang=$(grep RUN: "$f" | grep -oE -e '-std=[a-z0-9]+' | head -1)
  cpu=; grep -qE '^ *# *include <[^>]*>|REQUIRES: system-darwin|__APPLE__' "$f" || cpu=$(grep RUN: "$f" | grep -oE -e '(-triple|--?target)[= ][a-z0-9_.-]+-linux[a-z-]*' | head -1 | sed 's/.*[= ]/--target=/')
  echo "$f -I $d $how $d/Inputs $std ${lang:--std=gnu17} $cpu"
done > "$D/files.txt"
one() { n=${1//\//_}; f=$1; perl -e 'alarm 30; exec @ARGV' "$C" -fsafe-c -fsyntax-only -ferror-limit=0 "${@:2}" $f 2>&1 | grep -E "^$1:[0-9]+:[0-9]+: (fatal )?error" > "$D/sc/$n"; }
export -f one
xargs -P 4 -I{} bash -c 'one {}' < "$D/files.txt" &
for mode in proven runtime; do
podman run --rm -i --network none -v "$top:/w" -v "$T/../..:/t:ro" -w /t/clang/test -e MODE=$mode -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
  while read f flags; do flags=${flags%%--target=*}; flags="${flags/..\/..\/safe-c-std//w/build/lax/std} -isystem /w/build/lax/mac"; timeout 30 /w/build/ftlc --strict --strict-bounds=$MODE -fsyntax-only -ferror-limit=0 -I /w/strict/include $flags -include /w/strict/include/safec.h $f 2>&1 < /dev/null |
    grep -E "^$f:[0-9]+:[0-9]+: error" > /w/build/lax/$MODE/${f//\//_}; done' < "$D/files.txt" &
done
wait
known=$top/strict/baseline/lax-c.txt
awk -v known="$known" -v files="$D/files.txt" -v D="$D" '
  function base(p) { sub(/.*\//, "", p); return p }
  BEGIN {
    while ((getline l < known) > 0) if (l !~ /^#/ && split(l, k, " ") > 1) why[k[1]] = 1
    while ((getline f < files) > 0) {
      sub(/ .*/, "", f)
      nf++; n = f; gsub(/\//, "_", n); split("", got); split("", seen)
      while ((getline l < (D "/proven/" n)) > 0) { split(l, a, ":"); got[a[2]] = 1; ft++ }
      while ((getline l < (D "/runtime/" n)) > 0) { split(l, a, ":"); got[a[2]] = 1; fr++ }
      while ((getline l < (D "/sc/" n)) > 0) {
        split(l, a, ":")
        # The compiler stopped here, so the rest of the file was not compared.
        if (l ~ /: fatal error: /) { cut++; print base(f) " not compared: " substr(l, index(l, "fatal"), 100); continue }
        if (a[2] in seen) continue; seen[a[2]] = 1; tot++
        if (a[2] in got) continue
        id = base(f) ":" a[2]
        if (id in why) { listed++; continue }
        lax++; sub(/^[^ ]* error: /, "", l); print id "  " substr(l, 1, 150)
      }
    }
    printf "lax-c: %d files, %d lines Safe C refuses, %d accepted by --strict, %d more listed with a reason, %d files cut short\n", nf, tot, lax, listed, cut
    exit (lax > 0 || cut > 0 || tot < 400 || ft < 400 || fr < 400)
  }'
