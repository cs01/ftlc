#!/bin/bash
# The sorting functions never touch memory outside the range, whatever the comparison says.
# Usage: strict/sort-test.sh        (after strict/build.sh)
top=$(cd "$(dirname "$0")/.." && pwd)
podman run --rm --network none -v "$top:/w:ro" -e FTLC_NOCACHE=1 ftlc-llvm bash -c '
cd /tmp; /w/build/ftlc -fhardened -std=c++23 -O2 -w /w/strict/tests/run/sort-any-comparison.cpp -o a || exit 1
one() { timeout 20 ./a $1 $2 >o.$1.$2 2>&1; r=$?; [ $r = 0 ] && echo sorted && return; [ $1 != 5 ] && grep -q "index out of range" o.$1.$2 && echo stopped && return; echo "comparison $1, seed $2: exit $r"; }
export -f one
(for m in 0 1 2 3 4 5; do for s in 0 1 2 3 4 5 6 7 8 9; do echo $m $s; done; done) | xargs -P 4 -L1 bash -c "one \$0 \$1" 2>/dev/null > all
grep "^comparison" all && exit 1
n=$(grep -c stopped all); [ "$n" -gt 0 ] || { echo "no run was stopped: the check is gone or the test is too weak"; exit 1; }
echo "ok: $(wc -l < all) runs, $n stopped by the check"'
