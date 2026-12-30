#!/bin/bash
# Never laxer: the real Safe C compiler (driver mode, every rule on) against ftlc --strict with its defaults,
# error lines per file. A line Safe C refuses and --strict accepts is a bug: each is printed with Safe C's message,
# and any that strict/baseline/lax-c.txt does not list with a reason makes this fail.
# Usage: strict/lax-c.sh            (after strict/build.sh)
top=$(cd "$(dirname "$0")/.." && pwd)
export T=$HOME/git/safe-c-release-0.5.26/src/clang/test C=$HOME/git/safe-c-release-0.5.26/src/build/bin/clang D=$top/build/lax
rm -rf "$D"; mkdir -p "$D/sc" "$D/ft"; cd "$T" || exit 1
export SDKROOT=$(xcrun --show-sdk-path)
[ -x "$C" ] || { echo "no Safe C compiler at $C"; exit 1; }
# split-file tests hold several files in one; x86 assembly is an error of its own on an Arm Mac.
grep -L split-file Sema/safe-c-*.c Frontend/safe-c-*.c | grep -v x86-asm > "$D/files.txt"
one() { n=${1//\//_}; perl -e 'alarm 30; exec @ARGV' "$C" -fsafe-c -fsyntax-only -ferror-limit=0 -I "$(dirname $1)" -I "$(dirname $1)/Inputs" $1 2>&1 | grep -E "^$1:[0-9]+:[0-9]+: (fatal )?error" > "$D/sc/$n"; }
export -f one
xargs -P 4 -I{} bash -c 'one {}' < "$D/files.txt" &
podman run --rm -i --network none -v "$top:/w" -v "$T:/t:ro" -w /t -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
  while read f; do timeout 30 /w/build/ftlc --strict -fsyntax-only -ferror-limit=0 -I /w/strict/include -I $(dirname $f) -I $(dirname $f)/Inputs -include /w/strict/include/safec.h $f 2>&1 < /dev/null |
    grep -E "^$f:[0-9]+:[0-9]+: error" > /w/build/lax/ft/${f//\//_}; done' < "$D/files.txt" &
wait
known=$top/strict/baseline/lax-c.txt
awk -v known="$known" -v files="$D/files.txt" -v D="$D" '
  function base(p) { sub(/.*\//, "", p); return p }
  BEGIN {
    while ((getline l < known) > 0) if (l !~ /^#/ && split(l, k, " ") > 1) why[k[1]] = 1
    while ((getline f < files) > 0) {
      nf++; n = f; gsub(/\//, "_", n); split("", got); split("", seen)
      while ((getline l < (D "/ft/" n)) > 0) { split(l, a, ":"); got[a[2]] = 1; ft++ }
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
    exit (lax > 0 || tot < 400 || ft < 400)
  }'
