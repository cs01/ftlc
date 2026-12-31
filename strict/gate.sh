#!/bin/bash
# The gate: exits non-zero if a runner fails, a suite unit got worse than the
# recorded baseline, or the suites checked fewer units than before. all.sh only
# prints scores; this is what a commit has to pass.
# Usage: strict/gate.sh            (after strict/build.sh)
#        strict/gate.sh --update   record today's results as the baseline (only when nothing got worse)
cd "$(dirname "$0")/.." || exit 1
bad=0
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT

# The podman VM can go on serving the old build/ftlc for a while after the Mac replaced it,
# and the gate would then judge the wrong compiler. Wait until both sides read the same bytes.
want=$(shasum -a 256 build/ftlc | cut -d' ' -f1)
[ -n "$want" ] || { echo "no build/ftlc"; exit 1; }
for try in 1 2 3 4 5 6 7 8 9 10; do
  got=$(podman run --rm --network none -v "$PWD:/w:ro" ftlc-llvm sha256sum /w/build/ftlc | cut -d' ' -f1)
  [ "$got" = "$want" ] && break
  sleep 1
done
[ "$got" = "$want" ] || { echo "gate: FAIL, the container does not see this build/ftlc"; exit 1; }

# Old scores must not stand in for a suite that did not run.
rm -f build/strict-suite.tsv build/strict-suite-cxx.tsv
runners="ann flow ban null bounds own cxx"
for t in $runners; do (bash strict/$t-test.sh > "$tmp/$t" 2>&1; echo $? > "$tmp/$t.rc") & done
wait
for t in $runners; do
  echo "$t: $(tail -1 "$tmp/$t")"
  [ "$(cat "$tmp/$t.rc")" = 0 ] || { tail -5 "$tmp/$t"; bad=1; }
done
# --strict-bounds=runtime makes no checks in C, so it may judge a file and not build one.
podman run --rm --network none -v "$PWD:/w:ro" ftlc-llvm bash -c '
  f=/w/strict/tests/run/overflow.c; c="/w/build/ftlc --strict -w $f"
  $c --strict-bounds=runtime -fsyntax-only && $c -o /tmp/a && ! $c --strict-bounds=runtime -o /tmp/b 2>/tmp/said && ! $c --strict-bounds=runtime -c -o /tmp/b.o 2>/dev/null &&
    grep -q "only works with" /tmp/said && ! [ -e /tmp/b ]' && echo "runtime mode: builds nothing" || { echo "runtime mode: it built a program without checks"; bad=1; }
bun strict/lib-notes.ts > "$tmp/notes" 2>&1 || bad=1
tail -5 "$tmp/notes"
bun strict/count-names.ts > "$tmp/names" 2>&1 || bad=1
tail -1 "$tmp/names"
bun strict/suite.ts > "$tmp/c" 2>&1 &
[ -f strict/suite-cxx.ts ] && { bun strict/suite-cxx.ts > "$tmp/cxx-suite" 2>&1 & }
wait
[ -s build/strict-suite.tsv ] || { echo "the C suites did not run"; tail -3 "$tmp/c"; bad=1; }
[ ! -f strict/suite-cxx.ts ] || [ -s build/strict-suite-cxx.tsv ] || { echo "the C++ suite did not run"; tail -3 "$tmp/cxx-suite"; bad=1; }
cat build/strict-suite.tsv build/strict-suite-cxx.tsv 2>/dev/null | grep -v '^unit' | sort > build/gate-now.tsv
base=strict/baseline/suite.tsv
if [ -f $base ]; then
  # unit, rc, caught, missed, extra: worse is a crash, more missed, more extra, or a unit that is gone.
  awk -F'\t' 'NR==FNR{rc[$1]=$2; m[$1]=$4; e[$1]=$5; next}
    {seen[$1]=1; if (!($1 in m)) next;
     if ($4 > m[$1] || $5 > e[$1] || ($2 > 1 && rc[$1] <= 1)) {printf "worse: %s  missed %d->%d  extra %d->%d  rc %d->%d\n", $1, m[$1], $4, e[$1], $5, rc[$1], $2; w=1}}
    END{for (u in m) if (!(u in seen)) {print "gone: " u; w=1} exit w}' $base build/gate-now.tsv || bad=1
else echo "no baseline: run strict/gate.sh --update"; bad=1; fi
awk -F'\t' '{u++; c+=$3; m+=$4; e+=$5; if ($4==0 && $5==0 && $2<=1) x++} END{printf "suites: %d units, %d exact, %d of %d refused lines caught, %d wrongly refused\n", u, x, c, c+m, e}' build/gate-now.tsv
if [ "${1:-}" = --update ]; then
  [ $bad = 0 ] || [ ! -f $base ] || { echo "not updated: something got worse"; exit 1; }
  cp build/gate-now.tsv $base; echo "baseline updated"; exit 0
fi
[ $bad = 0 ] && echo "gate: pass" || echo "gate: FAIL"
exit $bad
