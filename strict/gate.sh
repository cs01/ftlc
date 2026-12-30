#!/bin/bash
# The gate: exits non-zero if a runner fails, a suite unit got worse than the
# recorded baseline, or the suites checked fewer units than before. all.sh only
# prints scores; this is what a commit has to pass.
# Usage: strict/gate.sh            (after strict/build.sh)
#        strict/gate.sh --update   record today's results as the baseline (only when nothing got worse)
cd "$(dirname "$0")/.." || exit 1
bad=0
for t in ann flow null bounds own cxx; do
  out=$(bash strict/$t-test.sh 2>&1); rc=$?
  echo "$t: $(echo "$out" | tail -1)"
  [ $rc = 0 ] || { echo "$out" | tail -5; bad=1; }
done
bun strict/suite.ts > /dev/null 2>&1
[ -f strict/suite-cxx.ts ] && bun strict/suite-cxx.ts > /dev/null 2>&1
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
