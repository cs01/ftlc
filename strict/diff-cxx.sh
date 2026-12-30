#!/bin/bash
# Compares every C++ error of two compilers, line, code and text: build/ftlc-base (kept from before a change) against
# build/ftlc, over our own tests, Safe C++'s tests with the flags each asks for, and generated programs.
# For a change that must alter no verdict. Prints the first differences and exits 1 if there is any.
# Usage: SAFE_C_SRC=... strict/diff-cxx.sh     (N: how many generated programs, 4000; SEED: 1)
set -u
top=$(cd "$(dirname "$0")/.." && pwd); cd "$top" || exit 2
# A new name each run: the podman VM can go on serving what a path held before, a compiler too.
rm -rf "$top"/build/diff-cxx*; name=build/diff-cxx-$$ out=$top/$name; mkdir -p "$out/cases"
[ -x build/ftlc-base ] || { echo "no build/ftlc-base: copy build/ftlc there before the change"; exit 2; }
bun strict/gen-cxx.ts --n "${N:-4000}" --seed "${SEED:-1}" --write "$out/cases" || exit 2
cp strict/tests/cxx/*.cpp "$out/cases"
for w in ftlc-base ftlc; do FTLC=build/$w bun strict/suite.ts --suite cxx > "$out/$w.suite" & done
want=$(shasum -a 256 build/ftlc | cut -d' ' -f1)
podman run --rm --network none -e name=$name -e want=$want -v "$top:/w" -v "$out/cases:/cases:ro" -w /w -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
[ "$(sha256sum build/ftlc | cut -d" " -f1)" = $want ] || { echo "diff-cxx: the container does not see this build/ftlc"; exit 1; }
one() {
  f=$1 std=$(sed -n "1s|^// \(-std=[a-z0-9+]*\).*|\1|p" "/cases/$1")
  for w in ftlc-base ftlc; do
    mkdir -p /tmp/$w
    timeout 60 build/$w --strict ${std:--std=c++20} -w -ferror-limit=0 -fsyntax-only -isystem strict/tests/cxx/sys -fapinotes -include strict/include/safec.h "/cases/$f" 2>&1 | grep -E ": (fatal )?error" | sed "s|^/cases/||" >/tmp/$w/$f
    echo "$f: exit ${PIPESTATUS[0]}" >>/tmp/$w/$f
  done
}
export -f one
ls /cases | xargs -P 6 -I{} bash -c "one {}"
for w in ftlc-base ftlc; do cat /tmp/$w/* >$name/$w.txt; done' || exit 1
wait
bad=0
for w in "$out/ftlc-base.txt $out/ftlc.txt" "build/strict-messages-ftlc-base.tsv build/strict-messages-ftlc.tsv"; do
  set -- $w; n=$(grep -c "error:\|^e" "$1"); [ "${n:-0}" -gt 500 ] || { echo "diff-cxx: only $n errors in $1"; bad=1; }
  diff <(sort "$1") <(sort "$2") > "$out/d" || { bad=1; cut -c1-${WIDTH:-260} "$out/d" | grep '^[<>]' | head -${SHOW:-40}; }
  echo "$n errors, $(grep -c '^[<>]' "$out/d") lines differ"
done
exit $bad
